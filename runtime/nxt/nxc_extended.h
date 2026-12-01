#pragma once
#include <filesystem>
#include <sstream>
// Included after the core adapter; physical RXE builds use NXCDefs.h instead.
namespace robomost::nxc {
inline constexpr unsigned int NA=65535;
inline double atan2(double y,double x){return std::atan2(y,x);}
inline double sinh(double x){return std::sinh(x);} inline double cosh(double x){return std::cosh(x);} inline double tanh(double x){return std::tanh(x);}
inline double sind(double x){return std::sin(x*PI/180);} inline double cosd(double x){return std::cos(x*PI/180);} inline double tand(double x){return std::tan(x*PI/180);}
inline double asind(double x){return std::asin(x)*180/PI;} inline double acosd(double x){return std::acos(x)*180/PI;} inline double atand(double x){return std::atan(x)*180/PI;} inline double atan2d(double y,double x){return std::atan2(y,x)*180/PI;}
inline double round(double x){return std::round(x);}
inline int Pos(const string &part,const string &value){auto n=value.find(part);return n==string::npos?-1:int(n);}
inline byte StrIndex(const string &s,unsigned int i){return i<s.size()?byte(s[i]):0;}
inline string StrReplace(string s,unsigned int i,const string &replacement){if(i<s.size())s.replace(i,replacement.size(),replacement);return s;}
inline int atoi(const string &s){return int(StrToNum(s));} inline long atol(const string &s){return long(StrToNum(s));}
inline string ByteArrayToStr(const Array<byte>&a){string s;for(std::size_t i=0;i<a.size()&&a[i];++i)s+=char(a[i]);return s;}
inline void ByteArrayToStrEx(const Array<byte>&a,string &s){s=ByteArrayToStr(a);}
inline void StrToByteArray(const string &s,Array<byte>&a){a=Array<byte>();for(unsigned char c:s)a.push(c);a.push(0);}
inline int EllipseOut(int x,int y,int rx,int ry,int options=0){Checkpoint();if(options&3)ClearScreen();if(rx<0||ry<0)return -1;screen.ellipse(x-rx,63-y-ry,2*rx+1,2*ry+1,(options&DRAW_OPT_FILL_SHAPE)!=0,(options&DRAW_OPT_INVERT)?ev3studio::display::Ink::Invert:ev3studio::display::Ink::Black);presentScreen();return 0;}
// Firmware loader error values are retained; storage is bounded and isolated
// per project and virtual brick. NXC Execution serializes task access; no
// storage lock may be held across a cooperative Checkpoint. No host path is accepted.
inline constexpr unsigned int LDR_SUCCESS=0,LDR_NOMOREHANDLES=0x8100,LDR_NOSPACE=0x8200,LDR_EOF=0x8500,LDR_FILENOTFOUND=0x8700,LDR_FILEISBUSY=0x8b00,LDR_FILEISFULL=0x8e00,LDR_FILEEXISTS=0x8f00,LDR_ILLEGALFILENAME=0x9200,LDR_ILLEGALHANDLE=0x9300;
namespace files {
struct File {string bytes;unsigned int capacity;}; struct Handle {string name;std::size_t position;bool write;};
inline std::map<string,File> entries;inline std::map<byte,Handle> handles;inline constexpr unsigned int capacity=60000;
inline bool valid(const string &s){return !s.empty()&&s.size()<=19&&s!="."&&s!=".."&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-';});}
inline bool loaded=false;
inline string storage(){return ::FileDataPath("nxt-files.dat");}
inline void load(){if(loaded)return;loaded=true;auto path=storage();if(!::FileExists(path)&&::FileExists(path+".bak"))path+=".bak";if(!::FileExists(path))return;
 const auto data=::ReadTextFile(path);if(data.size()>300000)throw std::runtime_error("Хранилище NXT слишком велико");std::istringstream input(data);string magic;std::getline(input,magic);if(magic!="RoboMost-NXT-files-1")throw std::runtime_error("Повреждено хранилище файлов NXT");
 string name,hex;unsigned int size,total=0;while(input>>name>>size>>hex){if(!valid(name)||entries.count(name)||size>capacity-total||entries.size()>=128||(hex!="-"&&(hex.size()%2||hex.size()/2>size)))throw std::runtime_error("Повреждена запись файла NXT");string bytes;if(hex!="-"){for(std::size_t i=0;i<hex.size();i+=2){auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};int a=digit(hex[i]),b=digit(hex[i+1]);if(a<0||b<0)throw std::runtime_error("Повреждены байты файла NXT");bytes+=char(a*16+b);}}entries[name]={bytes,size};total+=size;}if(!input.eof())throw std::runtime_error("Неполная запись хранилища NXT");}
inline void save(){std::ostringstream output;output<<"RoboMost-NXT-files-1\n";const char*digits="0123456789abcdef";for(const auto &entry:entries){output<<entry.first<<' '<<entry.second.capacity<<' ';if(entry.second.bytes.empty())output<<'-';for(unsigned char c:entry.second.bytes)output<<digits[c>>4]<<digits[c&15];output<<'\n';}
 const auto path=storage();::WriteTextFile(path+".tmp",output.str(),false);std::error_code error;const auto dest=std::filesystem::u8path(path),tmp=std::filesystem::u8path(path+".tmp"),bak=std::filesystem::u8path(path+".bak");std::filesystem::remove(bak,error);error.clear();if(std::filesystem::exists(dest))std::filesystem::rename(dest,bak,error);if(error)throw std::runtime_error("Не удалось сохранить резервную копию файлов NXT");std::filesystem::rename(tmp,dest,error);if(error)throw std::runtime_error("Не удалось сохранить файлы NXT");}
inline byte next(){for(int i=1;i<=16;++i)if(!handles.count(byte(i)))return byte(i);return 0;}
inline bool busy(const string&s){for(auto &h:handles)if(h.second.name==s)return true;return false;}
}
inline unsigned int FreeMemory(){files::load();unsigned int n=0;for(auto &f:files::entries)n+=f.second.capacity;return files::capacity-n;}
inline unsigned int CreateFile(const string&name,unsigned int size,byte &handle){files::load();Checkpoint();handle=0;if(!files::valid(name))return LDR_ILLEGALFILENAME;if(files::entries.count(name))return LDR_FILEEXISTS;if(files::entries.size()>=128)return LDR_NOSPACE;if(size>FreeMemory())return LDR_NOSPACE;auto h=files::next();if(!h)return LDR_NOMOREHANDLES;files::entries[name]={"",size};files::save();files::handles[h]={name,0,true};handle=h;return 0;}
inline unsigned int OpenFileRead(const string&name,uint_t &size,byte &handle){files::load();Checkpoint();handle=0;auto f=files::entries.find(name);if(f==files::entries.end())return LDR_FILENOTFOUND;auto h=files::next();if(!h)return LDR_NOMOREHANDLES;size=uint_t(f->second.bytes.size());files::handles[h]={name,0,false};handle=h;return 0;}
inline unsigned int OpenFileAppend(const string&name,uint_t &size,byte &handle){auto result=OpenFileRead(name,size,handle);if(!result){auto &h=files::handles[handle];h.write=true;h.position=size;size=uint_t(files::entries.at(name).capacity-h.position);}return result;}
inline unsigned int CloseFile(byte handle){files::load();Checkpoint();return files::handles.erase(handle)?0:LDR_ILLEGALHANDLE;}
inline unsigned int DeleteFile(const string&name){files::load();Checkpoint();if(files::busy(name))return LDR_FILEISBUSY;if(!files::entries.erase(name))return LDR_FILENOTFOUND;files::save();return 0;}
inline unsigned int RenameFile(const string&oldName,const string&newName){files::load();Checkpoint();if(!files::valid(newName))return LDR_ILLEGALFILENAME;if(files::entries.count(newName))return LDR_FILEEXISTS;auto f=files::entries.find(oldName);if(f==files::entries.end())return LDR_FILENOTFOUND;if(files::busy(oldName))return LDR_FILEISBUSY;files::entries[newName]=f->second;files::entries.erase(f);files::save();return 0;}
inline unsigned int WriteString(byte handle,const string&s,uint_t &count){files::load();Checkpoint();count=0;auto h=files::handles.find(handle);if(h==files::handles.end()||!h->second.write)return LDR_ILLEGALHANDLE;auto &f=files::entries.at(h->second.name);auto n=std::min<std::size_t>(s.size(),f.capacity-h->second.position);f.bytes.append(s,0,n);h->second.position+=n;count=uint_t(n);files::save();return n==s.size()?0:LDR_FILEISFULL;}
inline unsigned int WriteLnString(byte handle,const string&s,uint_t &count){return WriteString(handle,s+"\r\n",count);}
inline unsigned int ReadLnString(byte handle,string&out){files::load();Checkpoint();out.clear();auto h=files::handles.find(handle);if(h==files::handles.end()||h->second.write)return LDR_ILLEGALHANDLE;auto &f=files::entries.at(h->second.name);if(h->second.position>=f.bytes.size())return LDR_EOF;while(h->second.position<f.bytes.size()){auto c=f.bytes[h->second.position++];if(c=='\n')break;if(c!='\r')out+=c;}return 0;}
}
namespace robomost::nxc {
inline unsigned int WriteBytes(byte handle,const Array<byte>&bytes,uint_t &count){string data;for(std::size_t i=0;i<bytes.size();++i)data+=char(bytes[i]);return WriteString(handle,data,count);}
inline unsigned int WriteBytesEx(byte handle,uint_t &count,const Array<byte>&bytes){string data;for(std::size_t i=0;i<std::min<std::size_t>(count,bytes.size());++i)data+=char(bytes[i]);return WriteString(handle,data,count);}
inline unsigned int ReadBytes(byte handle,uint_t &count,Array<byte>&bytes){files::load();Checkpoint();bytes=Array<byte>();auto h=files::handles.find(handle);if(h==files::handles.end()||h->second.write){count=0;return LDR_ILLEGALHANDLE;}auto &f=files::entries.at(h->second.name);auto wanted=count;auto n=std::min<std::size_t>(wanted,f.bytes.size()-h->second.position);for(std::size_t i=0;i<n;++i)bytes.push(byte(f.bytes[h->second.position++]));count=uint_t(n);return n<wanted?LDR_EOF:0;}
template<class T>unsigned int Write(byte handle,const T &value){static_assert(std::is_arithmetic<T>::value,"NXC binary Write requires a numeric value");uint_t count;return WriteString(handle,string(reinterpret_cast<const char*>(&value),sizeof(T)),count);}
template<class T>unsigned int Read(byte handle,T &value){static_assert(std::is_arithmetic<T>::value,"NXC binary Read requires a numeric value");Array<byte>a;uint_t count=sizeof(T);auto result=ReadBytes(handle,count,a);if(result)return result;unsigned char *p=reinterpret_cast<unsigned char*>(&value);for(std::size_t i=0;i<sizeof(T);++i)p[i]=a[i];return 0;}
inline int GetPixel(int x,int y){return x>=0&&x<100&&y>=0&&y<64?screen.pixel(x,63-y):0;}
// Local mailbox semantics: queue bounds and peek/remove are independent of
// the transport. Peer delivery is supplied by the shared-world mailbox API.
namespace bluetooth {inline std::array<string,4> peers;}
namespace mailboxes {
inline string encode(const string &value){string out;const char*digits="0123456789abcdef";for(unsigned char c:value){out+=digits[c>>4];out+=digits[c&15];}return out;}
inline bool decode(const string &hex,string &out){out.clear();if(hex.size()%2||hex.size()>116)return false;auto digit=[](char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};for(std::size_t i=0;i<hex.size();i+=2){int a=digit(hex[i]),b=digit(hex[i+1]);if(a<0||b<0)return false;out+=char(a*16+b);}return true;}
}
inline int SendMessage(byte queue,const string &message){Checkpoint();if(queue>=20)return -17;if(message.size()>58)return -18;return int(StrToNum(::ev3studio::detail::Request("nxt_mail_write",{std::to_string(queue),mailboxes::encode(message)})));}
inline int ReceiveMessage(byte queue,bool clear,string &message){Checkpoint();message.clear();if(queue>=20)return -17;auto response=::ev3studio::detail::Request("nxt_mail_read",{std::to_string(queue),clear?"1":"0"});auto split=response.find('|');if(split==string::npos)return -18;int status=int(StrToNum(response.substr(0,split)));if(status)return status;return mailboxes::decode(response.substr(split+1),message)?0:-18;}
inline int SendRemoteString(byte conn,byte queue,const string &value){Checkpoint();if(conn>3||queue>=10||value.size()>58)return -17;if(conn && bluetooth::peers[conn].empty())return -16;if(conn)::ConnectRobot(bluetooth::peers[conn]);::SendMessage("nxt/"+std::to_string(queue),mailboxes::encode(value));return 0;}
inline int SendRemoteNumber(byte conn,byte queue,long_t value){string raw;for(int i=0;i<4;++i)raw+=char(ulong_t(value)>>(8*i));return SendRemoteString(conn,queue,raw);}
inline int SendRemoteBool(byte conn,byte queue,bool value){return SendRemoteString(conn,queue,string(1,char(value)));}
inline int RemoteMessageWrite(byte conn,byte queue,const string&value){return SendRemoteString(conn,queue,value);}
inline int ReceiveRemoteString(byte queue,bool clear,string &value){return queue<10?ReceiveMessage(queue,clear,value):-17;}
inline int ReceiveRemoteNumber(byte queue,bool clear,long_t &value){value=0;string raw;auto status=ReceiveRemoteString(queue,clear,raw);if(!status&&raw.size()==4){ulong_t n=0;for(int i=0;i<4;++i)n|=ulong_t(byte(raw[i]))<<(8*i);value=long_t(n);}return status;}
inline int ReceiveRemoteBool(byte queue,bool clear,bool &value){value=false;string raw;auto status=ReceiveRemoteString(queue,clear,raw);if(!status&&!raw.empty())value=byte(raw[0])!=0;return status;}

}
namespace robomost::nxc {
inline unsigned int ConnectRobot(const string&peer,byte slot=1){Checkpoint();if(slot<1||slot>3||peer.empty())return 0xffff;::ConnectRobot(peer);bluetooth::peers[slot]=peer;return 0;}
inline unsigned int DisconnectRobot(byte slot=1){Checkpoint();if(slot<1||slot>3)return 0xffff;::ev3studio::detail::Request("nxt_disconnect",{bluetooth::peers[slot]});bluetooth::peers[slot].clear();return 0;}
inline double RoundNumber(double value){return std::round(value);}
}
namespace robomost::nxc {
namespace rs485 {inline bool enabled=false;}
inline void UseRS485(){Checkpoint();rs485::enabled=true;}
inline int RS485Initialize(){UseRS485();return 0;}
inline int RS485Enable(){UseRS485();return 0;}
inline int RS485Disable(){Checkpoint();rs485::enabled=false;return 0;}
inline bool RS485DataAvailable(){Checkpoint();return rs485::enabled&&::MessageAvailable("nxt/rs485");}
inline bool RS485SendingData(){Checkpoint();return false;}
inline void RS485Status(bool&sending,bool&available){sending=false;available=RS485DataAvailable();}
inline int RS485Write(const Array<byte>&bytes){Checkpoint();if(!rs485::enabled)return -16;if(bytes.size()>128)return -18;string encoded;const char*hex="0123456789abcdef";for(std::size_t i=0;i<bytes.size();++i){encoded+=hex[bytes[i]>>4];encoded+=hex[bytes[i]&15];}::SendMessage("nxt/rs485",encoded);return 0;}
inline int RS485Read(Array<byte>&bytes){Checkpoint();bytes=Array<byte>();if(!RS485DataAvailable())return 0;auto encoded=::ReadMessage("nxt/rs485");if(encoded.size()%2||encoded.size()>256)return -18;auto digit=[](char c)->int{return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;};for(std::size_t i=0;i<encoded.size();i+=2){int a=digit(encoded[i]),b=digit(encoded[i+1]);if(a<0||b<0){bytes=Array<byte>();return -18;}bytes.push(byte(a*16+b));}return 0;}
inline int SendRS485String(const string&s){Array<byte>a;StrToByteArray(s,a);return RS485Write(a);}
inline int SendRS485Number(long_t n){Array<byte>a;for(unsigned int i=0;i<4;++i)a.push(byte(ulong_t(n)>>(8*i)));a.push(0);return RS485Write(a);}
inline int SendRS485Bool(bool b){Array<byte>a{byte(b),0};return RS485Write(a);}
}
namespace robomost::nxc {
namespace i2c {inline std::array<Array<byte>,4> replies;inline std::array<int,4> status{{-32,-32,-32,-32}};}
inline long I2CWrite(byte port,byte length,const Array<byte>&request){Checkpoint();inputPort(port);i2c::replies[port]=Array<byte>();if(request.size()<2||request.size()>16||length>16)return i2c::status[port]=-19;if(inputTypes[port]!=SENSOR_TYPE_LOWSPEED&&inputTypes[port]!=SENSOR_TYPE_LOWSPEED_9V)return i2c::status[port]=-19;
 // The standard ultrasonic sensor exposes its eight echoes at 0x42..0x49.
 // Unknown devices report communication failure instead of fabricated data.
 const auto kind=::ev3studio::detail::Request("nxt_sensor_kind",{std::to_string(int(port)+1)});
 if(kind=="nxt_i2c"||kind=="nxt_servo") {
     string hex;const char*digits="0123456789abcdef";for(std::size_t i=0;i<request.size();++i){hex+=digits[request[i]>>4];hex+=digits[request[i]&15];}
     const auto response=::ev3studio::detail::Request("nxt_i2c",{std::to_string(int(port)+1),std::to_string(int(length)),hex});
     const auto split=response.find('|');if(split==string::npos)return i2c::status[port]=-32;
     const int status=int(StrToNum(response.substr(0,split)));if(status)return i2c::status[port]=status;
     const auto bytes=response.substr(split+1);if(bytes.size()!=std::size_t(length)*2)return i2c::status[port]=-32;
     for(std::size_t i=0;i<bytes.size();i+=2)i2c::replies[port].push(byte(std::strtoul(bytes.substr(i,2).c_str(),nullptr,16)));
     return i2c::status[port]=0;
 }
 if(kind!="nxt_ultrasonic")return i2c::status[port]=-32;
 if(request[0]!=2)return i2c::status[port]=-32;
 byte reg=request[1];if(!length)return i2c::status[port]=-32;if(length){for(int n=0;n<length;++n){auto at=reg+n;if(at>=0x42&&at<=0x49)i2c::replies[port].push(at==0x42?byte(std::clamp(SensorUS(port),0,255)):255);else return i2c::status[port]=-32;}}
 return i2c::status[port]=0;}
inline long I2CCheckStatus(byte port){Checkpoint();inputPort(port);return i2c::status[port];}
inline byte I2CBytesReady(byte port){return I2CCheckStatus(port)==0?byte(i2c::replies[port].size()):0;}
inline long I2CStatus(byte port,byte &count){count=I2CBytesReady(port);return I2CCheckStatus(port);}
inline long I2CRead(byte port,byte count,Array<byte>&data){Checkpoint();inputPort(port);data=Array<byte>();if(i2c::status[port])return i2c::status[port];if(count>i2c::replies[port].size())return -32;for(byte i=0;i<count;++i)data.push(i2c::replies[port][i]);Array<byte> rest;for(std::size_t i=count;i<i2c::replies[port].size();++i)rest.push(i2c::replies[port][i]);i2c::replies[port]=rest;return 0;}
inline long LowspeedWrite(byte port,byte count,const Array<byte>&request){return I2CWrite(port,count,request);}
inline long LowspeedRead(byte port,byte count,Array<byte>&data){return I2CRead(port,count,data);}
inline long LowspeedCheckStatus(byte port){return I2CCheckStatus(port);}
inline long LowspeedStatus(byte port,byte&count){return I2CStatus(port,count);}
inline byte LowspeedBytesReady(byte port){return I2CBytesReady(port);}
inline int ReadI2CRegister(byte port,byte address,byte reg,byte &value){Array<byte> request{address,reg},reply;int status=I2CWrite(port,1,request);if(status)return status;status=I2CRead(port,1,reply);if(!status)value=reply[0];return status;}
inline int WriteI2CRegister(byte port,byte address,byte reg,byte value){Array<byte> request{address,reg,value};return I2CWrite(port,0,request);}
}
namespace robomost::nxc {
inline string MidStr(const string&s,unsigned int i,unsigned int n){return SubStr(s,i,n);}
inline string LeftStr(const string&s,unsigned int n){return s.substr(0,n);}
inline string RightStr(const string&s,unsigned int n){return s.substr(s.size()-std::min<std::size_t>(n,s.size()));}
inline int strlen(const string&s){return StrLen(s);}
inline string strcat(string &target,const string &value){target+=value;return target;}
inline string strcpy(string &target,const string &value){target=value;return target;}
inline int strcmp(const string&a,const string&b){return a==b?0:a<b?-1:1;}
inline int toupper(int c){return c>='a'&&c<='z'?c-32:c;}
inline int tolower(int c){return c>='A'&&c<='Z'?c+32:c;}
inline int isdigit(int c){return c>='0'&&c<='9';} inline int isalpha(int c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
inline int isalnum(int c){return isalpha(c)||isdigit(c);} inline int isspace(int c){return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\v'||c=='\f';}
inline int isupper(int c){return c>='A'&&c<='Z';} inline int islower(int c){return c>='a'&&c<='z';}
template<class T>void arrayRange(const Array<T>&a,long &start,long &count){if(start==65535)start=0;if(count==65535)count=-1;if(start<0||std::size_t(start)>a.size())throw std::out_of_range("NXC: начало диапазона массива вне границ");if(count<0)count=long(a.size())-start;if(count<0||std::size_t(count)>a.size()-start)throw std::out_of_range("NXC: длина диапазона массива вне границ");}
template<class T>double ArraySum(const Array<T>&a,long start,long count){arrayRange(a,start,count);double sum=0;for(long i=start;i<start+count;++i)sum+=a[i];return sum;}
template<class T>double ArrayMean(const Array<T>&a,long start,long count){arrayRange(a,start,count);return count?ArraySum(a,start,count)/count:0;}
template<class T>double ArraySumSqr(const Array<T>&a,long start,long count){arrayRange(a,start,count);double sum=0;for(long i=start;i<start+count;++i)sum+=double(a[i])*a[i];return sum;}
template<class T>T ArrayMin(const Array<T>&a,long start,long count){arrayRange(a,start,count);if(!count)throw std::out_of_range("NXC: минимум пустого массива");T value=a[start];for(long i=start+1;i<start+count;++i)value=std::min(value,T(a[i]));return value;}
template<class T>T ArrayMax(const Array<T>&a,long start,long count){arrayRange(a,start,count);if(!count)throw std::out_of_range("NXC: максимум пустого массива");T value=a[start];for(long i=start+1;i<start+count;++i)value=std::max(value,T(a[i]));return value;}
template<class T>void ArraySort(Array<T>&out,const Array<T>&a,long start,long count){arrayRange(a,start,count);std::vector<T> sorted;for(long i=start;i<start+count;++i)sorted.push_back(a[i]);std::sort(sorted.begin(),sorted.end());out=Array<T>();for(const auto&v:sorted)out.push(v);}
inline void SetVolume(byte volume){Checkpoint();if(volume>4)throw std::out_of_range("Громкость NXT: 0…4");soundVolume=volume;::SetSoundVolume(volume*25);}
inline byte Volume(){Checkpoint();return byte(soundVolume);}
inline void SetSoundVolume(byte volume){SetVolume(volume);}
inline byte SoundVolume(){return Volume();}
}
namespace robomost::nxc {
inline ::BrickButton brickButton(byte button){if(button>3)throw std::out_of_range("Неверная кнопка NXT");static constexpr int bits[]={::Back,::Right,::Left,::Enter};return static_cast<::BrickButton>(bits[button]);}
inline byte ButtonCount(byte button,bool reset){Checkpoint();return byte(::GetButtonPressCount(brickButton(button),reset));}
inline byte ButtonPressCount(byte button){return ButtonCount(button,false);}
inline byte ButtonReleaseCount(byte button){Checkpoint();return byte(::GetButtonReleaseCount(brickButton(button),false));}
inline constexpr byte BTNSTATE_PRESSED_STATE=0x80;
inline byte ButtonState(byte button){return ButtonPressed(button,false)?BTNSTATE_PRESSED_STATE:0;}
inline long keepAliveTick=0;
inline byte sleepTimeoutMinutes=0;
inline long ResetSleepTimer(){Checkpoint();keepAliveTick=CurrentTick();return long(sleepTimeoutMinutes)*60000;}
inline void SetSleepTimeout(byte minutes){Checkpoint();sleepTimeoutMinutes=minutes;keepAliveTick=CurrentTick();}
inline byte SleepTimeout(){Checkpoint();return sleepTimeoutMinutes;}
inline void SetSleepTime(byte minutes){SetSleepTimeout(minutes);}
inline byte SleepTime(){return SleepTimeout();}
inline byte SleepTimer(){Checkpoint();return !sleepTimeoutMinutes?0:byte(std::max<long>(0,long(sleepTimeoutMinutes)-(CurrentTick()-keepAliveTick)/60000));}
inline void PowerDown(){Off(OUT_ABC);StopSound();ClearScreen();::ev3studio::detail::Request("nxt_power",{"off"});StopAllTasks();}
inline void CheckSleep(){if(sleepTimeoutMinutes&&::Time()-keepAliveTick>=long(sleepTimeoutMinutes)*60000){sleepTimeoutMinutes=0;PowerDown();}}
}
namespace robomost::nxc {
inline byte rm_log_handle=0;inline uint_t rm_log_written=0;
inline unsigned int LogOpen(const string&name,uint_t capacity=4096){auto status=CreateFile(name,capacity,rm_log_handle);if(status==LDR_FILEEXISTS)status=OpenFileAppend(name,capacity,rm_log_handle);return status;}
inline unsigned int LogText(const string&value){return WriteLnString(rm_log_handle,value,rm_log_written);}
inline unsigned int LogNumber(double value){return LogText(NumToStr(value));}
inline unsigned int LogValueAtTime(double value){return LogText(NumToStr(CurrentTick())+";"+NumToStr(value));}
inline unsigned int LogClose(){return CloseFile(rm_log_handle);}
}

namespace robomost::nxc {
inline int PlayFileEx(const string&filename,byte volume,bool loop){Checkpoint();if(volume>4)return -1;cancelSoundWorker();soundFile=true;const auto path=::RuntimeResourcePath(filename);if(!loop){::ev3studio::detail::Request("sound_file",{path,std::to_string(int(volume)*25)});return 0;}soundWorker=::StartTask([=]{for(;;){::ev3studio::detail::Request("sound_file",{path,std::to_string(int(volume)*25)});while(::IsSoundPlaying())::Wait(5);}});return 0;}
inline int PlayFile(const string&filename){return PlayFileEx(filename,byte(soundVolume),false);}
inline byte SoundState(){Checkpoint();return ::IsSoundPlaying()?(soundFile?2:3):0;}
inline byte SoundFlags(){return SoundState()?2:0;}
}

namespace robomost::nxc {
inline constexpr byte MS_ADDR_NXTSERVO=0xb0;
inline constexpr int NXTSERVO_POS_CENTER=1500,NXTSERVO_POS_MIN=500,NXTSERVO_POS_MAX=2500;
inline constexpr byte NXTSERVO_SERVO_1=0,NXTSERVO_SERVO_2=1,NXTSERVO_SERVO_3=2,NXTSERVO_SERVO_4=3,NXTSERVO_SERVO_5=4,NXTSERVO_SERVO_6=5,NXTSERVO_SERVO_7=6,NXTSERVO_SERVO_8=7;
inline int SetNXTServoPosition(byte port,byte address,byte servo,uint_t position){if(servo>7||position<500||position>2500)return -19;Array<byte> request{address,byte(0x42+servo*2),byte(position),byte(position>>8)};return int(I2CWrite(port,0,request));}
inline int SetNXTServoQuickPosition(byte port,byte address,byte servo,byte position){if(servo>7||position<50||position>250)return -19;return WriteI2CRegister(port,address,byte(0x5a+servo),position);}
inline int SetNXTServoSpeed(byte port,byte address,byte servo,byte speed){return servo>7?-19:WriteI2CRegister(port,address,byte(0x52+servo),speed);}
inline uint_t NXTServoPosition(byte port,byte address,byte servo){if(servo>7)throw std::out_of_range("Канал NXTServo: 0…7");Array<byte> request{address,byte(0x42+servo*2)},reply;if(I2CWrite(port,2,request)||I2CRead(port,2,reply))throw std::runtime_error("NXTServo не отвечает на I²C");return uint_t(reply[0]+(uint_t(reply[1])<<8));}
inline byte NXTServoSpeed(byte port,byte address,byte servo){if(servo>7)throw std::out_of_range("Канал NXTServo: 0…7");byte value=0;if(ReadI2CRegister(port,address,byte(0x52+servo),value))throw std::runtime_error("NXTServo не отвечает на I²C");return value;}
}
