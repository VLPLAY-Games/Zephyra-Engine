#include "zephyra/interface_language.h"
static const char *const rows[][4]={
#include "interface_strings.inc"
};
int z_interface_entry_count(void){return (int)(sizeof rows/sizeof rows[0]);}
const char *z_interface_entry(int i,int column){return i>=0&&i<z_interface_entry_count()&&column>=0&&column<4?rows[i][column]:NULL;}
/* Translate a rendered diagnostic without treating its contents as a printf
 * format. Captured filenames/values are copied verbatim, never interpreted. */
static bool conversion(const char **cursor,char *kind) {
    const char *p=*cursor;if(*p!='%'||p[1]=='%')return false;p++;
    while(*p&&strchr("-+ #0.123456789*hljztL",*p))p++;
    if(!*p||!strchr("diouxXfFeEgGaAcsp",*p))return false;
    *kind=*p;*cursor=p+1;return true;
}
static const char *rendered(int language,const char *text) {
    static _Thread_local char buffers[16][8192];static _Thread_local unsigned next;
    if(!text||strlen(text)>=8192)return text;
    for(int row=0;row<z_interface_entry_count();row++) {
        const char *format=rows[row][1];size_t literals=0;int slots=0;
        for(const char *p=format;*p;){char kind;if(conversion(&p,&kind))slots++;else {literals++;p++;}}
        if(!slots||slots>16||literals<6)continue;
        const char *starts[16];size_t lengths[16];int count=0;const char *p=format,*input=text;bool match=true;
        while(*p&&match) {
            char kind;const char *begin=p;
            if(!conversion(&p,&kind)){if(!*input||*p!=*input){match=false;break;}p++;input++;continue;}
            const char *end=p;while(*end&&*end!='%')end++;
            char delimiter[1024];size_t size=(size_t)(end-p);if(size>=sizeof delimiter){match=false;break;}memcpy(delimiter,p,size);delimiter[size]=0;
            const char *finish=size?strstr(input,delimiter):input+strlen(input);
            if(!finish||(finish==input&&kind!='s')){match=false;break;}
            if(kind!='s'&&kind!='c'&&kind!='p')for(const char *v=input;v<finish;v++)if(!strchr("0123456789abcdefABCDEFxX+-. eEinfNaINFn",*v)){match=false;break;}
            if(p==begin){match=false;break;}
            starts[count]=input;lengths[count++]=(size_t)(finish-input);input=finish;
        }
        if(!match||*input||count!=slots)continue;
        char *out=buffers[next++%16];size_t used=0;int arg=0;const char *translated=rows[row][language+1];
        while(*translated&&used<8191) {char kind;if(conversion(&translated,&kind)){if(arg>=count||lengths[arg]>8191-used){match=false;break;}memcpy(out+used,starts[arg],lengths[arg]);used+=lengths[arg++];}else out[used++]=*translated++;}
        out[used]=0;if(match&&!*translated&&arg==count)return out;
    }
    return text;
}
const char *z_interface_text(int language,const char *key,const char *english) {
    if(language<0||language>2)language=0;
    for(int i=0;i<z_interface_entry_count();i++) {
        if(key&&*key ? !strcmp(key,rows[i][0]) : english&&!strcmp(english,rows[i][1]))return rows[i][language+1];
    }
    return english?(language?rendered(language,english):english):"";
}
