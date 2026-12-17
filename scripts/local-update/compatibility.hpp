#pragma once
#include "version.h"
#include <string>
namespace update {
inline bool validSelection(unsigned mask){return mask && !(mask & ~65528u);}
inline bool cumulativeBaseline(const std::string& installed){
    return installed == BASE_SHA ||
            installed == "7daf1e3b1dd830154198c799471fe29ebe6480c2553f68f8277364aa2e5e164a" ||
            installed == "9684c586982311b30ed83047112a20428b6b3491f58cd5435ebeb39377b040cc" ||
            installed == "36d38ed8bb354e8de24f07c1bf18ea8c97291b8436f5f1dca1f86da202ccc8b2" ||
            installed == "13f52d21aa2caa9221b3aafbe774321b9788be2cf42c37ed2f173ee135becb34" ||
            installed == "602a77376a856f97b350c2777709e2c7b10075724fc754532612dbc16e10c7d9" ||
            installed == "009d0d04dbcdb87e33947b58a23748d6277111ddef4778bea7aaef422a5680c2" ||
            installed == "a5a220ab16ccc80ebddc5b8e85367ec02c51ceb2b06f162add900cae6ccb3837" ||
            installed == "9de9c03df3b718d892c22485ff1c697b7c94277d1baa6ce106862b8921371533" ||
            installed == "03ee399b8974afe566c08e3e497bb3e1409f4d85d0dfb38e0c80c6240d0e6b5b" ||
            installed == "c2dfdce25aba3fb9832c2123d8d703f8119dd46ea75f15998e7e655e1a84d6b6" ||
            installed == "0d88f9c7c3e72341eba50ced0769d705f22c017828b1d4ef1c9cb2c4ffd4a1d0";

}
}
