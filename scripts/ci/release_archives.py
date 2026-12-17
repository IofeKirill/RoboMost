"""Private, resumable transfer. Never reads signing credentials or publishes the site."""
import argparse
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
from urllib.parse import urlencode, urlsplit
import zipfile

ROOT = 'app:/RoboMost'
PLATFORMS = {'windows-x86_64': 'Setup.exe', 'linux-x64': 'Linux-x64.zip',
             'macos-x64': 'macOS-x64.dmg', 'macos-arm64': 'macOS-arm64.dmg'}
SUPPORT = ('1-Publish.cmd','Prepare.ps1','Sign.php','Publish.py','README-RU.txt','builds.json','notes.txt')

def require(ok, message):
    if not ok:
        raise ValueError(message)

def sha(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024*1024), b''):
            result.update(chunk)
    return result.hexdigest()

def names(version):
    require(re.fullmatch(r'\d{1,4}\.\d{1,4}\.\d{1,4}',version), 'Invalid release version')
    return [f'RoboMost-{version}-{kind}.zip' for kind in ('Release','Sources')]

def pack(version, kit, out):
    release, source = names(version)
    source = out/source
    with zipfile.ZipFile(source) as archive:
        manifest = json.loads(archive.read('RoboMost/SOURCE_MANIFEST.json'))
        require(manifest['version'] == version, 'Source version mismatch')
        require(archive.testzip() is None, 'Corrupted sources')
        for item in archive.namelist():
            require(not re.search(r'(^|/)(\.git/|\.env(?:$|\.)|private\.key$|id_rsa$|id_ed25519$|[^/]*\.pfx$)',item,re.I),
                    'Private or development files in sources')
    cfg = json.loads((kit/'builds.json').read_text(encoding='utf-8-sig'))
    check = [(cfg['platforms'][key],f'RoboMost-{version}-{suffix}') for key,suffix in PLATFORMS.items()]
    check.append((cfg['patch'], f'Windows-{version}.zip'))
    for meta, name in check:
        f=kit/name
        require(meta['name']==name and f.is_file() and f.stat().st_size==meta['size']>0
                and sha(f)==meta['sha256'], 'Missing or invalid '+name)
    require(sha(kit/'notes.txt')==cfg['notes'], 'Invalid release notes')
    targets = list(SUPPORT)+[name for _,name in check]
    require(all((kit/name).is_file() and not (kit/name).is_symlink() and (kit/name).stat().st_size
                for name in targets), 'Missing or indirect publisher files')
    with tempfile.TemporaryDirectory(dir=out) as temp:
        path=Path(temp)/release
        with zipfile.ZipFile(path, 'x', allowZip64=True) as archive:
            for name in targets:
                # The exact same input produces the same digest on retries.
                header=zipfile.ZipInfo(name)
                header.file_size=(kit/name).stat().st_size
                with (kit/name).open('rb') as src, archive.open(header,'w',force_zip64=True) as dst:
                    shutil.copyfileobj(src,dst,1024*1024)
        with zipfile.ZipFile(path) as archive:
            require(archive.testzip() is None,'Corrupted release')
        path.replace(out/release)
    return [sha(out/release),sha(source)]

class Disk:
    def __init__(self):
        self.token=os.environ.get('YANDEX_DISK_TOKEN')
        require(self.token, 'Set YANDEX_DISK_TOKEN for the application folder')

    def request(self, method, subpath='', **params):
        conn=http.client.HTTPSConnection('cloud-api.yandex.net',timeout=90)
        try:
            conn.request(method, '/v1/disk/resources'+subpath+'?'+urlencode(params),
                         headers={'Authorization':'OAuth '+self.token})
            reply=conn.getresponse()
            body=reply.read(65536)
            if reply.status==404 and method=='GET' and not subpath:
                return None
            if reply.status==409 and method=='PUT' and not subpath:
                return None
            require(200<=reply.status<300, 'Disk request failed: HTTP '+str(reply.status))
            return json.loads(body) if body else {}
        finally:
            conn.close()

    def info(self, path):
        data=self.request('GET',path=path,fields='type,sha256,public_url,public_key')
        require(not data or not (data.get('public_url') or data.get('public_key')), 'Shared path rejected')
        return data

    def mkdir(self, path):
        self.request('PUT',path=path)
        require((self.info(path) or {}).get('type')=='dir','Expected private directory')

    def wait(self, path, digest):
        for _ in range(60):
            found=self.info(path)
            if found and found.get('sha256'):
                require(found['sha256']==digest,'Remote SHA-256 mismatch')
                return
            time.sleep(2)
        raise TimeoutError('No remote checksum received')

    def put(self, path, src, digest):
        if not self.info(path):
            upload=self.request('GET','/upload',path=path,overwrite='false')
            url=urlsplit(upload['href'])
            require(url.scheme=='https' and url.hostname and not url.username and
                    url.port in (None,443) and upload['method']=='PUT','Invalid upload URL')
            # Only file bytes go to the pre-authorised URL, never the OAuth header.
            conn=http.client.HTTPSConnection(url.hostname,timeout=600,blocksize=262144)
            try:
                with src.open('rb') as stream:
                    conn.request('PUT',url.path+('?'+url.query if url.query else ''),body=stream,
                                 headers={'Content-Length':str(src.stat().st_size)})
                require(conn.getresponse().status in (200,201,202),'Upload failed')
            finally:
                conn.close()
        self.wait(path,digest)

def transfer(disk, version, digests, out=None):
    files=names(version)
    require(len(digests)==2 and all(re.fullmatch('[a-f0-9]{64}',s) for s in digests),'Invalid SHA-256')
    target=ROOT+'/'+version
    staging=ROOT+'/incoming/'+version
    for folder in (ROOT,ROOT+'/incoming',staging):
        disk.mkdir(folder)
    pending=[]
    for name,digest in zip(files,digests):
        dst=target+'/'+name
        if disk.info(dst):
            disk.wait(dst,digest)
            continue
        src=staging+'/'+name
        if out is not None:
            disk.put(src,out/name,digest)
        else:
            disk.wait(src,digest)
        pending.append((src,dst,digest))
    if out is None:
        # Only promote after BOTH checks passed. Reruns tolerate an interrupted move.
        disk.mkdir(target)
        for src,dst,digest in pending:
            disk.request('POST','/move', **{'from':src,'path':dst,'overwrite':'false'})
            disk.wait(dst,digest)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('version')
    parser.add_argument('--kit',type=Path)
    parser.add_argument('--out',type=Path, default=Path.cwd())
    action=parser.add_mutually_exclusive_group()
    action.add_argument('--deliver',action='store_true')
    action.add_argument('--finalize',nargs=2,metavar=('RELEASE_SHA','SOURCES_SHA'))
    args=parser.parse_args()
    version=args.version
    if args.finalize:
        transfer(Disk(),version,args.finalize)
        print('Private archives verified:',version)
        return
    require(args.kit,'Provide --kit')
    digests=pack(version,args.kit,args.out)
    for name,digest in zip(names(version),digests):
        print(digest,name)
    if args.deliver:
        transfer(Disk(),version,digests,args.out)
        env=os.environ.copy()
        env.pop('YANDEX_DISK_TOKEN',None)
        subprocess.run(['gh','workflow','run','release-disk.yml','--repo','IofeKirill/RoboMost',
                        '-f','version='+version,'-f','release_sha='+digests[0],
                        '-f','sources_sha='+digests[1]],env=env,check=True)
if __name__=='__main__':
    main()
