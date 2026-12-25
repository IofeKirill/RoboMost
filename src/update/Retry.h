#pragma once
namespace studio::updates::retry {
// Win32 ERROR_ACCESS_DENIED, SHARING_VIOLATION, LOCK_VIOLATION, USER_MAPPED_FILE.
constexpr int lockDelay(int attempt,unsigned long code) {
    constexpr int ms[]={100,200,400,800,1200,1600,2000,2000};
    return attempt>=0 && attempt<8 && (code==5 || code==32 || code==33 || code==1224) ? ms[attempt] : 0;
}
constexpr bool transientHttp(int code) {
    return code==408 || code==429 || code==500 || code==502 || code==503 || code==504;
}
constexpr int downloadDelay(int attempt) {
    return attempt==0 ? 750 : attempt==1 ? 2000 : 0;
}
}
