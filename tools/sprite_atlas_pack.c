/* Deterministic single-page shelf packer, with extruded edges and matching normal pages. */
#include "zephyra/sprite2d.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include <stdio.h>
#include <limits.h>

typedef struct Entry { char name[64],path[256],normal[256];unsigned char *color,*norm;int w,h,x,y; } Entry;
static Entry entries[Z_ATLAS_REGIONS];
static bool text_safe(const char *p){return *p&&!strchr(p,'"')&&!strchr(p,'\n')&&!strchr(p,'\r');}
static int order(const void *pa,const void *pb){const Entry *a=pa,*b=pb;if(a->h!=b->h)return b->h-a->h;if(a->w!=b->w)return b->w-a->w;return strcmp(a->name,b->name);}
static void extrude(unsigned char *page,int size,const unsigned char *src,const Entry *e,int padding){
    for(int y=-padding;y<e->h+padding;y++)for(int x=-padding;x<e->w+padding;x++){
        int sx=x<0?0:x>=e->w?e->w-1:x,sy=y<0?0:y>=e->h?e->h-1:y;
        memcpy(page+((size_t)(e->y+y)*size+e->x+x)*4,src+((size_t)sy*e->w+sx)*4,4);
    }
}
static bool number(const char *s,int *out){char *end;long n=strtol(s,&end,10);if(!*s||*end||n<0||n>INT_MAX)return false;*out=(int)n;return true;}
int main(int argc,char **argv){
    if(argc<6){fprintf(stderr,"Usage: %s output.zatlas page.png size padding name=color[,normal] ...\nSingle page <=4096; normal images required for every entry if present.\n",argv[0]);return 1;}
    int size,padding,count=argc-5;bool normals=false,ok=count<=Z_ATLAS_REGIONS&&number(argv[3],&size)&&number(argv[4],&padding)&&size>=16&&size<=4096&&padding>=1&&padding<=32;
    ok=ok&&strlen(argv[1])<256&&strlen(argv[2])<240&&text_safe(argv[1])&&text_safe(argv[2])&&strcmp(argv[1],argv[2]);
    if(!ok){fprintf(stderr,"Invalid size, padding, count or output path\n");return 1;}
    char normal_page[256];snprintf(normal_page,sizeof normal_page,"%s.normal.png",argv[2]);
    for(int i=0;i<count&&ok;i++){
        Entry *e=&entries[i];const char *eq=strchr(argv[i+5],'=');if(!eq||eq==argv[i+5]||eq-argv[i+5]>=64||strlen(eq+1)>=512){ok=false;break;}
        memcpy(e->name,argv[i+5],(size_t)(eq-argv[i+5]));const char *comma=strchr(eq+1,',');size_t n=comma?(size_t)(comma-eq-1):strlen(eq+1);
        if(n==0||n>=sizeof e->path||(comma&&strlen(comma+1)>=sizeof e->normal)){ok=false;break;}
        memcpy(e->path,eq+1,n);if(comma)snprintf(e->normal,sizeof e->normal,"%s",comma+1);
        if(i==0)normals=comma!=NULL;else if(normals!=(comma!=NULL)){ok=false;break;}
        ok=text_safe(e->name)&&text_safe(e->path)&&(!normals||text_safe(e->normal));
        for(int j=0;j<i;j++)if(!strcmp(e->name,entries[j].name))ok=false;
        /* Avoid overwriting any input with any output. */
        if(!strcmp(e->path,argv[1])||!strcmp(e->path,argv[2])||!strcmp(e->path,normal_page)||!strcmp(e->normal,argv[1])||!strcmp(e->normal,argv[2])||!strcmp(e->normal,normal_page))ok=false;
        if(!ok)break;e->color=z_image_load_rgba(e->path,&e->w,&e->h);
        ok=e->color&&e->w>0&&e->h>0&&e->w+2*padding<=size&&e->h+2*padding<=size;
        if(ok&&normals){int w,h;e->norm=z_image_load_rgba(e->normal,&w,&h);ok=e->norm&&w==e->w&&h==e->h;}
    }
    if(ok){qsort(entries,(size_t)count,sizeof entries[0],order);int x=0,y=0,row=0;
        for(int i=0;i<count;i++){Entry *e=&entries[i];int w=e->w+2*padding,h=e->h+2*padding;
            if(x+w>size){x=0;y+=row;row=0;}if(y+h>size){ok=false;break;}e->x=x+padding;e->y=y+padding;x+=w;if(h>row)row=h;}
    }
    if(ok){
        unsigned char *page=z_alloc((size_t)size*size*4),*normal=normals?z_alloc((size_t)size*size*4):NULL;
        for(int i=0;i<count;i++){extrude(page,size,entries[i].color,&entries[i],padding);if(normals)extrude(normal,size,entries[i].norm,&entries[i],padding);}
        char temp_image[300],temp_normal[300],temp_atlas[300];
        snprintf(temp_image,sizeof temp_image,"%s.tmp",argv[2]);snprintf(temp_normal,sizeof temp_normal,"%s.tmp",normal_page);snprintf(temp_atlas,sizeof temp_atlas,"%s.tmp",argv[1]);
        ok=stbi_write_png(temp_image,size,size,4,page,size*4)!=0;
        if(normals)ok=ok&&stbi_write_png(temp_normal,size,size,4,normal,size*4)!=0;
        FILE *f=ok?fopen(temp_atlas,"wb"):NULL;if(!f)ok=false;
        if(f){fprintf(f,"zatlas 1 %d %d\ntexture \"%s\"\n",size,size,argv[2]);if(normals)fprintf(f,"normal \"%s\"\n",normal_page);
            for(int i=0;i<count;i++){Entry *e=&entries[i];fprintf(f,"region \"%s\" %d %d %d %d\n",e->name,e->x,e->y,e->w,e->h);}bool error=ferror(f)!=0;if(fclose(f)!=0)error=true;ok=ok&&!error;}
        if(ok)ok=z_replace_file(temp_image,argv[2]);if(ok&&normals)ok=z_replace_file(temp_normal,normal_page);if(ok)ok=z_replace_file(temp_atlas,argv[1]);
        remove(temp_image);remove(temp_normal);remove(temp_atlas);z_free(page);z_free(normal);
    }
    for(int i=0;i<count;i++){z_image_free(entries[i].color);z_image_free(entries[i].norm);}
    if(!ok){fprintf(stderr,"Atlas packing failed: invalid input, full page, or write error\n");return 1;}
    printf("Packed %d sprites into %dx%d: %s\n",count,size,size,argv[1]);return 0;
}
