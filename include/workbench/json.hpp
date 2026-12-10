#pragma once
#include <cmath>
#include <ostream>
#include <string>
namespace workbench {
inline void json_string(std::ostream& out,const std::string& value) {
    out << '"';const char* hex="0123456789abcdef";
    for(unsigned char c:value) {
        if(c=='"' || c=='\\') out << '\\' << static_cast<char>(c);
        else if(c<32) out << "\\u00" << hex[c>>4] << hex[c&15];
        else out << static_cast<char>(c);
    }
    out << '"';
}
inline void json_number(std::ostream& out,double value) {if(std::isfinite(value))out<<value;else out<<"null";}
}
