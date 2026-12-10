#include "workbench/v4l2_device.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct named_control { const char* name; uint32_t id; const char* units; };
static const struct named_control controls[]={
    {"exposure_absolute",V4L2_CID_EXPOSURE_ABSOLUTE,"100 microseconds"},
    {"exposure_auto",V4L2_CID_EXPOSURE_AUTO,"V4L2 exposure menu enum"},
    {"gain",V4L2_CID_GAIN,"driver-defined; not calibrated dB"},
    {"autogain",V4L2_CID_AUTOGAIN,"boolean"},
    {"white_balance_temperature",V4L2_CID_WHITE_BALANCE_TEMPERATURE,"Kelvin"},
    {"auto_white_balance",V4L2_CID_AUTO_WHITE_BALANCE,"boolean"},
    {"focus_absolute",V4L2_CID_FOCUS_ABSOLUTE,"driver-defined lens position"},
    {"focus_auto",V4L2_CID_FOCUS_AUTO,"boolean"}
};
static void string_json(const char* text) {
    const unsigned char* p=(const unsigned char*)text;
    putchar('"');
    for(;*p;++p) {
        if(*p=='"' || *p=='\\') {putchar('\\');putchar(*p);}
        else if(*p<32) printf("\\u%04x",*p);
        else putchar(*p);
    }
    putchar('"');
}
static int failure(const char* stage,const char* path,int code) {
    printf("{\"schema_version\":1,\"kind\":\"v4l2_probe\",\"simulated\":false,\"physical_behavior_verified\":false,\"ok\":false,\"stage\":");
    string_json(stage);printf(",\"device\":");string_json(path);printf(",\"errno\":%d,\"error\":",code);string_json(strerror(code));puts("}");return 1;
}
int main(int argc,char** argv) {
    const char* path="/dev/video0";
    const char* set_name=NULL;
    int32_t requested=0;
    int i,fd,accepted=0,set_error=0;
    struct v4l2_capability capability;
    for(i=1;i<argc;++i) {
        if(!strcmp(argv[i],"--help")) {puts("v4l2_probe [--device /dev/videoN] [--set NAME INTEGER]\nRead-only by default; --set explicitly writes one listed V4L2 control. No register/kernel changes.\nNames: exposure_absolute exposure_auto gain autogain white_balance_temperature auto_white_balance focus_absolute focus_auto");return 0;}
        if(!strcmp(argv[i],"--device") && i+1<argc) path=argv[++i];
        else if(!strcmp(argv[i],"--set") && i+2<argc && !set_name) {
            char* end;long value;
            set_name=argv[++i];errno=0;value=strtol(argv[++i],&end,10);
            if(errno || !*argv[i] || *end || value<INT32_MIN || value>INT32_MAX) {fputs("Expected int32 control value\n",stderr);return 2;}
            requested=(int32_t)value;
        } else {fputs("Invalid arguments; use --help\n",stderr);return 2;}
    }
    if(set_name) {
        for(i=0;i<(int)(sizeof(controls)/sizeof(controls[0]));++i) if(!strcmp(set_name,controls[i].name)) break;
        if(i==(int)(sizeof(controls)/sizeof(controls[0]))) {fputs("Unknown named control\n",stderr);return 2;}
    }
    fd=wb_v4l2_open(path,set_name!=NULL);
    if(fd<0) return failure("open",path,errno);
    if(wb_v4l2_probe(fd,&capability,wb_v4l2_ioctl)<0) {int saved=errno;close(fd);return failure("querycap",path,saved);}
    if(set_name) {
        for(i=0;i<(int)(sizeof(controls)/sizeof(controls[0]));++i) if(!strcmp(set_name,controls[i].name)) break;
        accepted=wb_v4l2_control_set(fd,controls[i].id,requested,wb_v4l2_ioctl)==0;
        if(!accepted)set_error=errno;
    }
    printf("{\"schema_version\":1,\"kind\":\"v4l2_probe\",\"simulated\":false,\"physical_behavior_verified\":false,\"ok\":%s,\"device\":",set_name && !accepted ? "false":"true");string_json(path);
    printf(",\"driver\":");string_json((const char*)capability.driver);printf(",\"card\":");string_json((const char*)capability.card);printf(",\"bus_info\":");string_json((const char*)capability.bus_info);
    printf(",\"capabilities\":%u,\"device_caps\":%u,\"single_planar_streaming_supported\":%s,\"requested\":",capability.capabilities,capability.device_caps,wb_v4l2_capture_supported(&capability)?"true":"false");
    if(set_name) {printf("{\"name\":");string_json(set_name);printf(",\"value\":%d,\"setter_accepted\":%s,\"errno\":%d}",requested,accepted?"true":"false",set_error);} else printf("null");
    printf(",\"controls\":[");
    for(i=0;i<(int)(sizeof(controls)/sizeof(controls[0]));++i) {
        struct wb_v4l2_control c;int result=wb_v4l2_control_read(fd,controls[i].id,&c,wb_v4l2_ioctl);
        int saved=result<0?errno:0;
        if(i)putchar(',');
        printf("{\"name\":");string_json(controls[i].name);printf(",\"id\":%u,\"available\":%s,\"units\":",controls[i].id,result==0?"true":"false");string_json(controls[i].units);
        if(result==0) {printf(",\"min\":%d,\"max\":%d,\"step\":%d,\"default\":%d,\"flags\":%u,\"reported\":",c.range.minimum,c.range.maximum,c.range.step,c.range.default_value,c.range.flags);if(c.has_value)printf("%d",c.value);else printf("null");}
        else printf(",\"errno\":%d",saved);
        putchar('}');
    }
    puts("],\"limitations\":\"V4L2 node/controller observations only; bus_info is not a permanent serial identity. Setter success/readback do not prove physical behavior. Driver calls may block.\"}");
    close(fd);return set_name && !accepted ? 1:0;
}
