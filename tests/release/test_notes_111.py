"""Regression checks for corrected release history and Settings."""
from pathlib import Path
import json
root = Path(__file__).resolve().parents[2]
changes = json.loads((root / "resources/home/changelog.json").read_bytes())
versions = [row['version'] for row in changes]
assert versions.count('1.1.0') == versions.count('1.1.1') == 1
assert versions.index('1.1.1') + 1 == versions.index('1.1.0')
current = changes[versions.index('1.1.1')]
previous = changes[versions.index('1.1.0')]
for locale, phone in [('ru','телефоне'),('en','phone'),('be','тэлефоне'),('kk','телефон'),('zh-Hans','手机')]:
    assert all(x in previous[locale][0] for x in ('RoboForma','LEGO','ZMROBO','VEX IQ'))
    assert phone in previous[locale][4] and 'RoboForma' in previous[locale][4]
    assert all(x in current[locale][0] for x in ('2D','3D'))
    assert len(current[locale]) == 5
cpp=(root/'src/app/MainWindow.cpp').read_text(encoding="utf-8")
about = 'RoboMost разработан с помощью искусственного интеллекта'
assert about in cpp and about not in str([current,previous])
assert 'robomostDownloadLink' not in cpp and 'Скачать RoboMost"' not in cpp
assert 'if (version != "1.1.0")' in cpp and 'updates::cachedReleaseNotes(' in cpp
print('OK, five locales, Settings, About and corrected history')
