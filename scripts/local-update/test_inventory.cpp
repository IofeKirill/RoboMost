#include "apply.hpp"
#include "inventory.hpp"
#include <openssl/evp.h>
#include <memory>
#include <iomanip>
#include <array>
using namespace update;
static std::string digest(const fs::path& f){
    std::ifstream input(f,std::ios::binary);
    std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> hash(EVP_MD_CTX_new(),EVP_MD_CTX_free);
    EVP_DigestInit_ex(hash.get(),EVP_sha256(),nullptr);
    std::array<char,65536> bytes;
    while(input){input.read(bytes.data(),bytes.size());EVP_DigestUpdate(hash.get(),bytes.data(),input.gcount());}
    unsigned char result[32];EVP_DigestFinal_ex(hash.get(),result,nullptr);
    std::ostringstream s;
    for(auto byte:result)s<<std::hex<<std::setfill('0')<<std::setw(2)<<int(byte);
    return s.str();
}
int main(int argc,char **argv){
    if(argc!=6)return 2;
    const auto index=fs::absolute(argv[1]);
    buildInventory(index,fs::absolute(argv[2]),fs::absolute(argv[3]),std::stoul(argv[4]),argv[5],digest);
}
