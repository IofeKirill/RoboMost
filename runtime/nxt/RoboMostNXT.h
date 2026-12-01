#ifndef ROBOMOST_NXT_API
#define ROBOMOST_NXT_API
#ifdef __ENHANCED_FIRMWARE
// RoboMost helpers built against real NBC/NXC firmware APIs.
inline unsigned int ConnectRobot(string peer, byte slot=1) {
 CommBTConnectionType request;
 request.Action=1; request.Name=peer; request.ConnectionSlot=slot;
 SysCommBTConnection(request);
 return request.Result;
}
inline unsigned int DisconnectRobot(byte slot=1) {
 CommBTConnectionType request;
 request.Action=0; request.Name=""; request.ConnectionSlot=slot;
 SysCommBTConnection(request);
 return request.Result;
}
inline float RoundNumber(float value) {
 if(value<0)return -floor(-value+0.5);
 return floor(value+0.5);
}
#endif // enhanced-only helpers
#endif
#ifndef ROBOMOST_NXT_LOG
#define ROBOMOST_NXT_LOG
byte rm_log_handle;
unsigned int rm_log_written;
inline unsigned int LogOpen(string filename, unsigned int capacity=4096) {
 unsigned int status=CreateFile(filename,capacity,rm_log_handle);
 if(status==LDR_FILEEXISTS)status=OpenFileAppend(filename,capacity,rm_log_handle);
 return status;
}
inline unsigned int LogText(string value){return WriteLnString(rm_log_handle,value,rm_log_written);}
inline unsigned int LogNumber(float value){return LogText(NumToStr(value));}
inline unsigned int LogValueAtTime(float value){return LogText(StrCat(NumToStr(CurrentTick()),";",NumToStr(value)));}
inline unsigned int LogClose(){return CloseFile(rm_log_handle);}
#endif
