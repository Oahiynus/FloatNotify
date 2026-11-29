#include <windows.h>
#include <magnification.h>
#include "GlassCapture.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>
#pragma comment(lib,"Magnification.lib")

namespace {
struct Zone { float left,top,right,bottom; int kind; }; // 0 text, 1 option/editor, 2 button
struct Pixel { unsigned char b,g,r,a; };
struct Optics { float x,y,tint,rim,ink,reflection,shade; };
using Image=std::vector<Pixel>;
float unit(float x){return std::clamp(x,0.f,1.f);}
float square(float x){return x*x;}
float roundedDepth(float qx,float qy,float r){
    return r-std::hypot(std::max(0.f,qx),std::max(0.f,qy))-std::min(std::max(qx,qy),0.f);
}
float softAxis(float x){return 4.f*std::log1p(std::exp(std::clamp(x*.25f,-60.f,60.f)));}
struct SamplingWindow;
thread_local SamplingWindow* activeSample{};
struct SamplingWindow {
    HWND host{},child{};
    GlassCapture capture;
    bool received{},changed{};
    int reason{-12};
    int sourceW{},sourceH{},w{},h{};
    float density{};
    bool hud{},facet{},paperInk{},localPaperDetail{},mixedPaper{},needsLightInk{};
    float paperStrength{};
    std::vector<float> ambient,windowEdge;
    Image fillMask;
    int maskW{},maskH{};
    Image glyphInk,textInk,crossingMask;
    bool hasCrossings{};
    std::vector<Zone> zones;
    std::vector<Optics> map;
    Image raw,nearBlur,farBlur,scratch,out;
    ~SamplingWindow(){capture.detach();if(host)DestroyWindow(host);}
    bool open(HWND card,int sw,int sh){
        if(!capture.ready())return false;
        host=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,L"STATIC",L"",WS_POPUP,0,0,sw,sh,nullptr,nullptr,nullptr,nullptr);
        if(!host)return false;
        child=CreateWindowW(L"Magnifier",L"",WS_CHILD|WS_VISIBLE,0,0,sw,sh,host,nullptr,nullptr,nullptr);
        if(!child)return false;
        return MagSetImageScalingCallback(child,read) && capture.attach(child,card,nullptr);
    }
    static BOOL CALLBACK read(HWND,void* src,MAGIMAGEHEADER hdr,void*,MAGIMAGEHEADER,RECT,RECT,HRGN){
        // Windows can pass an internal HWND here. The active synchronous request owns the frame.
        auto s=activeSample;
        if(!s)return TRUE;
        if(!src){s->reason=-13;return FALSE;}
        if(hdr.width!=s->sourceW || hdr.height!=s->sourceH){s->reason=-14;return FALSE;}
        if(hdr.stride<hdr.width*4 || hdr.offset+size_t(hdr.height-1)*hdr.stride+hdr.width*4>hdr.cbSize){s->reason=-15;return FALSE;}
        const auto data=static_cast<const unsigned char*>(src)+hdr.offset;
        // The windowed magnifier delivers desktop DIB pixels in B,G,R byte order.
        for(int y=0;y<s->h;++y){
            int sy=(int)((y+.5)*s->sourceH/s->h);
            const auto row=reinterpret_cast<const Pixel*>(data+size_t(sy)*hdr.stride);
            auto dest=s->raw.data()+y*s->w;
            if(s->sourceW==s->w){
                if(std::memcmp(dest,row,s->w*sizeof(Pixel))){s->changed=true;std::memcpy(dest,row,s->w*sizeof(Pixel));}
            }else for(int x=0;x<s->w;++x){
                auto p=row[(int)((x+.5)*s->sourceW/s->w)];
                if(std::memcmp(&dest[x],&p,sizeof p)){s->changed=true;dest[x]=p;}
            }
        }
        s->received=true;return TRUE;
    }
    void configureMap(){
        float width=w/density,height=h/density,r=std::min({hud?29.f:30.f,width/2,height/2});
        float roll=std::min(26.f,height*.27f),strength=hud?16.f:27.f;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            float px=(x+.5f)/density,py=(y+.5f)/density;
            float xx=px-width/2,yy=py-height/2;
            float qx=std::abs(xx)-width/2+r,qy=std::abs(yy)-height/2+r;
            float d=std::max(0.f,roundedDepth(qx,qy,r));
            float vx=softAxis(qx),vy=softAxis(qy),norm=std::max(1.e-25f,std::hypot(vx,vy));
            float nx=std::copysign(vx/norm,xx),ny=std::copysign(vy/norm,yy);
            float slope=std::exp(-d/roll),u=unit(1-d/(hud?8.f:12.f)),rim=u*u*(3-2*u);
            float bend=strength*square(slope)*(.62f+.38f*slope)*(1+.085f*rim),tint=1-square(slope);
            float fx=0,fy=0,nearest=1.e6f;
            for(const auto& z:zones){
                if(!z.kind){
                    float dx=std::max({z.left-px,0.f,px-z.right}),dy=std::max({z.top-py,0.f,py-z.bottom});
                    nearest=std::min(nearest,dx*dx+dy*dy);
                }else if(px>=z.left && px<=z.right && py>=z.top && py<=z.bottom){
                    float hw=(z.right-z.left)/2,hh=(z.bottom-z.top)/2,rr=std::min({z.kind==2?14.f:12.f,hw,hh});
                    float cx=px-z.left-hw,cy=py-z.top-hh;
                    float a=std::abs(cx)-hw+rr,b=std::abs(cy)-hh+rr,arc=std::hypot(std::max(0.f,a),std::max(0.f,b));
                    float depth=rr-arc-std::min(std::max(a,b),0.f),band=z.kind==2?4.5f:7.f;
                    if(depth<=0||depth>=band)continue;
                    float gain=square(1-depth/band)*std::min(1.f,depth*1.6f)*(z.kind==2?.62f:1.f);
                    fx=std::copysign(arc?std::max(0.f,a)/arc:float(a>b),cx)*gain;
                    fy=std::copysign(arc?std::max(0.f,b)/arc:float(b>=a),cy)*gain;
                }
            }
            float incidence=-.68f*nx-.73f*ny,front=std::max(0.f,incidence),back=std::max(0.f,-incidence);
            float lip=std::exp(-d/7),gloss=.83f*std::exp(-square(d-.9f)/2.3f)+.29f*std::exp(-d/6);
            float shine=std::clamp(gloss*(.12f+1.10f*std::pow(front,5.f)+.68f*std::pow(back,7.f))+.062f*front*front*front*lip*rim,0.f,.95f);
            float facing=-.68f*fx-.73f*fy;
            float shade=lip*(.023f+.11f*square(1-std::abs(incidence)))+.292f*(.18f+.82f*back)*lip*(1-lip)*rim+.075f*std::max(0.f,-facing);
            shine+=(1-shine)*(.52f*std::max(0.f,facing)+.14f*std::max(0.f,-facing));
            map[y*w+x]={std::clamp(x-density*(nx*bend+xx*.024f*tint+10*fx),0.f,float(w-1)),
                         std::clamp(y-density*(ny*bend+yy*.024f*tint+10*fy),0.f,float(h-1)),
                         tint,rim,std::exp(-nearest/288),shine,shade};
        }
    }
    void blurPass(const Image& from,Image& to,int radius,bool vertical){
        int lines=vertical?w:h,count=vertical?h:w,step=vertical?w:1,n=radius*2+1;
        for(int line=0;line<lines;++line){
            int base=vertical?line:line*w,sb=0,sg=0,sr=0;
            auto get=[&](int k){return from[base+std::clamp(k,0,count-1)*step];};
            for(int k=-radius;k<=radius;++k){auto p=get(k);sb+=p.b;sg+=p.g;sr+=p.r;}
            for(int k=0;k<count;++k){
                to[base+k*step]={(unsigned char)(sb/n),(unsigned char)(sg/n),(unsigned char)(sr/n),255};
                auto old=get(k-radius),next=get(k+radius+1);sb+=next.b-old.b;sg+=next.g-old.g;sr+=next.r-old.r;
            }
        }
    }
    static float brightness(Pixel p){return .2126f*p.r+.7152f*p.g+.0722f*p.b;}
    // Estimate the field behind printed detail. A black glyph on a light page
    // should not move the card into its night treatment.
    bool measureAmbient(){
        int grid=std::max(4,(int)std::round(8*density));
        int cols=(w-1)/grid+2,rows=(h-1)/grid+2,nightCells=0;
        std::vector<float> levels(size_t(cols)*rows);
        int step=std::max(2,(int)std::round(4*density));
        for(int y=0;y<rows;++y)for(int x=0;x<cols;++x){
            std::array<float,49> patch;
            int rx=std::min(3*step,(w-1)/2),ry=std::min(3*step,(h-1)/2);
            int cx=std::clamp(x*grid,rx,w-1-rx),cy=std::clamp(y*grid,ry,h-1-ry),n=0;
            for(int j=-3;j<=3;++j)for(int k=-3;k<=3;++k)
                patch[n++]=brightness(raw[std::clamp(cy+j*step,0,h-1)*w+std::clamp(cx+k*step,0,w-1)]);
            std::nth_element(patch.begin(),patch.begin()+24,patch.end());
            levels[y*cols+x]=patch[24];nightCells+=patch[24]<170;
        }
        paperStrength=0;
        mixedPaper=false;
        if(nightCells*100<cols*rows){
            // A sheet with printed strokes has bright neighbourhood medians.
            // Fade in only when the entire sampled field clears the window-edge range.
            if(paperInk){
                // A dense printed character can lower one median. A real dark
                // surface also lowers its neighbouring patches.
                float floor=255;
                for(int y=0;y+1<rows;++y)for(int x=0;x+1<cols;++x){
                    int i=y*cols+x;
                    floor=std::min(floor,std::max({levels[i],levels[i+1],levels[i+cols],levels[i+cols+1]}));
                }
                paperStrength=unit((floor-178)/42);
            }
            return false;
        }
        // Require a continuous dark patch; a few dark glyph medians on paper
        // can trigger the legacy mixed-frame path by themselves.
        if(localPaperDetail){
            for(int y=0;y+1<rows && !mixedPaper;++y)for(int x=0;x+1<cols;++x){
                int i=y*cols+x;
                if(std::max({levels[i],levels[i+1],levels[i+cols],levels[i+cols+1]})<150){
                    mixedPaper=true;break;
                }
            }
        }
        ambient.resize(size_t(w)*h);
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            int i=(y/grid)*cols+x/grid;
            float fx=float(x%grid)/grid,fy=float(y%grid)/grid;
            float top=levels[i]+fx*(levels[i+1]-levels[i]);
            float bottom=levels[i+cols]+fx*(levels[i+cols+1]-levels[i+cols]);
            ambient[y*w+x]=top+fy*(bottom-top);
        }
        return true;
    }
    // A broad change on opposite sides is a window edge. Guide the coarse
    // ambient estimate along its normal, taking three samples along the tangent
    // so a single white stroke does not make a dark window look like paper.
    void resolveWindowEdges(){
        auto field=ambient;
        windowEdge.resize(field.size());
        int reach=std::max(1,(int)std::round(9*density)),step=std::max(1,(int)std::round(3*density));
        auto index=[&](int x,int y){return std::clamp(y,0,h-1)*w+std::clamp(x,0,w-1);};
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            int i=y*w+x;
            float a=field[index(x-reach,y)],b=field[index(x+reach,y)];
            float c=field[index(x,y-reach)],d=field[index(x,y+reach)];
            bool acrossX=std::abs(a-b)>=std::abs(c-d);
            if(!acrossX){a=c;b=d;}
            float edge=unit((std::abs(a-b)-50)/75);
            windowEdge[i]=edge;
            if(edge<=0)continue;
            int dx=acrossX?0:step,dy=acrossX?step:0;
            float m=brightness(raw[i]),p=brightness(raw[index(x-dx,y-dy)]),q=brightness(raw[index(x+dx,y+dy)]);
            float guide=std::clamp(m,std::min(p,q),std::max(p,q));
            ambient[i]+=edge*(std::clamp(guide,std::min(a,b),std::max(a,b))-field[i]);
        }
    }
    static float nightWeight(float field){
        float t=unit((170-field)/54);
        return t*t*(3-2*t);
    }
    void lucentInk(bool night){
        needsLightInk=paperStrength>0;
        if(!night && !needsLightInk)return;
        maskW=(w+3)/4;maskH=(h+3)/4;glyphInk.resize(size_t(maskW)*maskH);
        fillMask.resize(glyphInk.size());
        for(int y=0;y<maskH;++y)for(int x=0;x<maskW;++x){
            const auto& m=map[((2*y+1)*h/(2*maskH))*w+(2*x+1)*w/(2*maskW)];
            float field=night?ambient[int(m.y)*w+int(m.x)]:255;
            float t=unit((139-field)/14);
            glyphInk[y*maskW+x]={(unsigned char)(48+201*t),(unsigned char)(37+209*t),(unsigned char)(24+217*t),255};
            needsLightInk|=t>0;
            {
                auto alpha=(unsigned char)std::round(255*(1-.84f*nightWeight(field)-.50f*paperStrength));
                fillMask[y*maskW+x]={alpha,alpha,alpha,alpha};
                needsLightInk|=alpha<255;
            }
        }
    }
    // Only the foreground brush of actual text samples this map. UI fills and icons
    // continue to use the original, lower-resolution maps.
    void makeTextInk(int mode){
        hasCrossings=false;
        if(mode==2)crossingMask.resize(out.size());
        textInk.resize(out.size());
        const int reach=std::max(2,(int)std::round(4*density));
        auto light=[&](int x,int y){return brightness(out[std::clamp(y,0,h-1)*w+std::clamp(x,0,w-1)]);};
        for(int y=0;y<h;++y){
            float my=std::clamp((y+.5f)*maskH/h-.5f,0.f,float(maskH-1));
            int top=int(my)*maskW,bottom=std::min(int(my)+1,maskH-1)*maskW;
            for(int x=0;x<w;++x){
                float mx=std::clamp((x+.5f)*maskW/w-.5f,0.f,float(maskW-1));
                int left=int(mx),right=std::min(left+1,maskW-1);
                auto row=[&](int at){return glyphInk[at+left].r+(mx-left)*(glyphInk[at+right].r-glyphInk[at+left].r);};
                float a=row(top),ink=unit((a+(my-int(my))*(row(bottom)-a)-24)/217);
                float lift=0;
                if(mode!=0 && ink>.8f){
                    Pixel p=out[y*w+x];
                    float luma=brightness(p);
                    int chroma=std::max({p.r,p.g,p.b})-std::min({p.r,p.g,p.b});
                    if(luma>140 && chroma<80){
                        // A narrow bright stroke has a darker pair of opposite flanks.
                        // A light window or the bright half of a straight seam does not.
                        float flank=std::min(std::max(light(x-reach,y),light(x+reach,y)),
                                             std::max(light(x,y-reach),light(x,y+reach)));
                        lift=unit((ink-.8f)*5)*unit((luma-140)/55)*unit((luma-flank-12)/45)*unit((80-chroma)/52.f);
                    }
                }
                if(mode==2){
                    const auto& m=map[y*w+x];
                    int sx=int(m.x),sy=int(m.y);
                    float mark=0;
                    if(lift>0){
                        // Require a narrow bright mark in the captured desktop as well
                        // as in the glass. This excludes specular rims and window seams.
                        auto backdrop=[&](int u,int v){return brightness(raw[std::clamp(v,0,h-1)*w+std::clamp(u,0,w-1)]);};
                        float v=backdrop(sx,sy);
                        float side=std::min(std::max(backdrop(sx-reach,sy),backdrop(sx+reach,sy)),
                                            std::max(backdrop(sx,sy-reach),backdrop(sx,sy+reach)));
                        mark=unit(2.6f*lift)*unit((v-side-24)/52);
                    }
                    auto alpha=(unsigned char)std::round(255*mark);
                    crossingMask[y*w+x]={alpha,alpha,alpha,alpha};
                    hasCrossings|=alpha!=0;
                }
                auto channel=[&](int dark,int bright){
                    float base=dark+(bright-dark)*ink;
                    return (unsigned char)std::round(base+(255-base)*lift);
                };
                textInk[y*w+x]={channel(40,251),channel(30,249),channel(19,245),255};
            }
        }
    }
    // Look for thin dark print with lighter neighbours on both sides, in both
    // the captured page and the refracted glass. Broad coloured areas and edges
    // are left alone. The compositor clips these marks to live letter shapes.
    void paperCrossings(){
        crossingMask.resize(out.size());hasCrossings=false;
        int reach=std::max(2,(int)std::round(4*density));
        auto valley=[&](const Image& buf,int x,int y){
            auto sample=[&](int u,int v){return brightness(buf[std::clamp(v,0,h-1)*w+std::clamp(u,0,w-1)]);};
            float sides=std::max(std::min(sample(x-reach,y),sample(x+reach,y)),
                                 std::min(sample(x,y-reach),sample(x,y+reach)));
            return unit((sides-sample(x,y)-18)/65);
        };
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            int i=y*w+x;auto& m=map[i];
            float mark=unit((202-brightness(out[i]))/74)*valley(out,x,y);
            if(mark>0)mark*=valley(raw,int(m.x),int(m.y))*paperStrength;
            auto a=(unsigned char)std::round(255*mark);
            crossingMask[i]={a,a,a,a};hasCrossings|=a!=0;
        }
    }
    void render(){
        int nearRadius=std::max(1,(int)std::round(2.2f*density)),farRadius=std::max(1,(int)std::round(6*density));
        blurPass(raw,scratch,nearRadius,false);blurPass(scratch,nearBlur,nearRadius,true);
        blurPass(nearBlur,scratch,farRadius,false);blurPass(scratch,farBlur,farRadius,true);
        float luminance=0;int samples=0;
        for(size_t i=0;i<raw.size();i+=73){auto p=raw[i];luminance+=.2126f*p.r+.7152f*p.g+.0722f*p.b;++samples;}
        luminance/=samples;
        float dark=unit((123-luminance)/62),paper=unit((luminance-198)/34);
        bool hasNight=facet && measureAmbient();
        if(hasNight)resolveWindowEdges();
        for(size_t i=0;i<map.size();++i){
            const auto& m=map[i];int ix=(int)m.x,iy=(int)m.y,base=iy*w+ix;
            int nextX=std::min(1,w-1-ix),nextY=iy+1<h?w:0;
            float ax=m.x-ix,ay=m.y-iy;
            float diff=unit((.08f+(.025f+.065f*(paper+dark))*m.tint+(.31f+.53f*paper+.25f*dark)*m.ink)*(1-.18f*m.rim));
            float night=0;
            if(hasNight){
                night=nightWeight(ambient[base]);
                float paperHere=unit((ambient[base]-198)/34);
                float dayDiff=unit((.08f+(.025f+.065f*paperHere)*m.tint+(.31f+.53f*paperHere)*m.ink)*(1-.18f*m.rim));
                float nightDiff=.075f+.085f*m.ink;
                diff=dayDiff+night*(nightDiff*(1-.18f*m.rim)-dayDiff);
                diff+=windowEdge[base]*(.05f-diff);
                if(mixedPaper){
                    // Use F's paper diffusion on the bright side. The seam and
                    // bevel keep their own optics; never add blur to either.
                    float t=unit((ambient[base]-178)/42);
                    float weight=t*t*(3-2*t)*(1-windowEdge[base])*(1-m.rim);
                    diff-=weight*std::max(0.f,diff-(.10f+.24f*m.ink));
                }
            }
            if(paperStrength>0)diff+=paperStrength*(1-m.rim)*(.10f+.24f*m.ink-diff);
            float medium=2*diff*(1-diff),soft=diff*diff,sharp=1-medium-soft;
            auto p=farBlur[base];float local=.2126f*p.r+.7152f*p.g+.0722f*p.b;
            float milk;
            {
                float veil=.035f+.455f*dark-.010f*paper+(.025f+.010f*dark)*m.tint;
                float light=local+(248-local)*veil,lack=185-light;
                float lift=(lack+std::sqrt(lack*lack+36))*.5f/std::max(35.f,248-light);
                milk=(veil+(1-veil)*(m.ink+.83f*dark*(1-m.ink))*std::min(.73f,lift))*(1-.115f*m.rim*(1-.75f*m.ink));
            }
            if(hasNight){
                // On the light side of a split, distant dark pixels must not add a white veil.
                float baseVeil=.035f-.010f*unit((ambient[base]-198)/34)+.025f*m.tint;
                float light=local+(248-local)*baseVeil,lack=185-light;
                float lift=(lack+std::sqrt(lack*lack+36))*.5f/std::max(35.f,248-light);
                float dayMilk=(baseVeil+(1-baseVeil)*m.ink*std::min(.73f,lift))*(1-.115f*m.rim*(1-.75f*m.ink));
                float nightMilk=.004f+.005f*m.tint;
                milk=dayMilk+night*(nightMilk-dayMilk);
                milk*=1-.80f*windowEdge[base];
            }
            if(paperStrength>0)milk+=paperStrength*(1-m.rim)*(.010f+.012f*m.tint-milk);
            auto channel=[&](const Image& buf,int k){
                const auto* a=reinterpret_cast<const unsigned char*>(&buf[base]);
                const auto* b=reinterpret_cast<const unsigned char*>(&buf[base+nextY]);
                return (a[k]+ax*(a[4*nextX+k]-a[k]))*(1-ay)+(b[k]+ax*(b[4*nextX+k]-b[k]))*ay;
            };
            unsigned char* dst=reinterpret_cast<unsigned char*>(&out[i]);
            // Reduce excess luminance towards the local glass colour with one RGB weight.
            float returned[3];
            for(int k=0;k<3;++k)
                returned[k]=sharp*channel(raw,k)+medium*channel(nearBlur,k)+soft*channel(farBlur,k);
            float shoulder=0,backgroundScale=1;
            if(night>0){
                float luma=.0722f*returned[0]+.7152f*returned[1]+.2126f*returned[2];
                float excess=std::max(0.f,luma-ambient[base]-14);
                float protection=.13f+.20f*m.ink*m.ink;
                shoulder=night*protection*excess/(excess+12);
                backgroundScale=std::min(1.f,ambient[base]/std::max(local,1.f));
            }
            for(int k=0;k<3;++k){
                float c=returned[k];
                c+=.045f*(1-night)*(c-local);
                if(shoulder>0){
                    float background=reinterpret_cast<const unsigned char*>(&p)[k]*backgroundScale;
                    c+=shoulder*(background-c);
                }
                c=(c+((250-2*k)-c)*milk)*(1-m.shade);
                dst[k]=(unsigned char)std::clamp(c+(255-c)*m.reflection+.5f,0.f,255.f);
            }
            dst[3]=255;
        }
        if(paperStrength>0)paperCrossings();
        if(facet)lucentInk(hasNight);
    }
    int frame(RECT rect,float dpi,bool compact,bool nextFacet,bool nextPaper,bool nextLocalPaper,const Zone* bounds,int count){
        int sw=rect.right-rect.left,sh=rect.bottom-rect.top;
        if(sw<=0||sh<=0||sw>8192||sh>8192||dpi<=0||count<0||count>2048)return -1;
        float den=std::min(1.35f,dpi);
        int nw=std::max(1,(int)std::round(sw*den/dpi)),nh=std::max(1,(int)std::round(sh*den/dpi));
        if(size_t(nw)*nh>2000000)return -1;
        bool resize=w!=nw||h!=nh,move=sourceW!=sw||sourceH!=sh;
        bool rebuild=resize||den!=density||compact!=hud||facet!=nextFacet||paperInk!=nextPaper||localPaperDetail!=nextLocalPaper||count!=zones.size()||(count && std::memcmp(zones.data(),bounds,count*sizeof(Zone)));
        if(resize){
            w=nw;h=nh;size_t n=size_t(w)*h;
            for(auto buf:{&raw,&nearBlur,&farBlur,&scratch,&out})buf->resize(n);
            map.resize(n);
        }
        if(move){
            sourceW=sw;sourceH=sh;
            if(!SetWindowPos(host,nullptr,0,0,sw,sh,SWP_NOACTIVATE|SWP_NOZORDER))return -10;
            if(!SetWindowPos(child,nullptr,0,0,sw,sh,SWP_NOACTIVATE|SWP_NOZORDER))return -1;
        }
        if(rebuild){
            density=den;hud=compact;facet=nextFacet;paperInk=nextPaper;localPaperDetail=nextLocalPaper;paperStrength=0;zones.clear();if(count)zones.assign(bounds,bounds+count);configureMap();
        }
        changed=rebuild;received=false;
        if(!capture.usable())return -11;
        activeSample=this;
        BOOL ok=MagSetWindowSource(child,rect);
        activeSample=nullptr;
        if(!ok)return -11;
        if(!received)return reason;
        if(!changed)return 0;
        render();return 1;
    }
};
}
extern "C" __declspec(dllexport) void* LiquidCreate(HWND card,int w,int h) noexcept {
    try{auto s=std::make_unique<SamplingWindow>();if(s->open(card,w,h))return s.release();}catch(...){}
    return nullptr;
}
extern "C" __declspec(dllexport) int LiquidFrame(SamplingWindow* s,int x,int y,int w,int h,float dpi,int flags,const Zone* bounds,int count,void** pixels,int* rw,int* rh) noexcept{
    try{int result=s->frame({x,y,x+w,y+h},dpi,(flags&1)!=0,(flags&8)!=0,(flags&16)!=0,(flags&32)!=0,bounds,count);*pixels=s->out.data();*rw=s->w;*rh=s->h;return result;}catch(...){return -1;}
}
extern "C" __declspec(dllexport) const unsigned char* LiquidInkMask(SamplingWindow* s,int* w,int* h) noexcept{
    *w=s->maskW;*h=s->maskH;
    if(!s->needsLightInk)return nullptr;
    return reinterpret_cast<const unsigned char*>(s->glyphInk.data());
}
extern "C" __declspec(dllexport) const void* LiquidTextInk(SamplingWindow* s,int overlap,int* w,int* h) noexcept{
    try{
        if(!s->needsLightInk)return nullptr;
        s->makeTextInk(overlap);*w=s->w;*h=s->h;return s->textInk.data();
    }catch(...){return nullptr;}
}
extern "C" __declspec(dllexport) const void* LiquidCrossings(SamplingWindow* s) noexcept{
    return s->hasCrossings?s->crossingMask.data():nullptr;
}
extern "C" __declspec(dllexport) const void* LiquidFillMask(SamplingWindow* s,int* paper) noexcept{
    *paper=s->paperStrength>0?1:0;
    return s->facet && s->needsLightInk?s->fillMask.data():nullptr;
}
extern "C" __declspec(dllexport) void LiquidDestroy(SamplingWindow* s) noexcept{delete s;}
