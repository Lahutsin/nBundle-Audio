#pragma once
#include <algorithm>
#include <cmath>

namespace drumix {
// Times are output frames. A gate can close during any stage, including attack.
struct Envelope {
    int attack=0,hold=0,decay=0,release=0,off=0;
    float sustain=1;
    bool gated=false;
    static Envelope fromMs(double rate,int length,float a,float h,float d,float s,float r,bool gate) {
        auto frames=[rate](float ms){return int(std::round(ms*rate*.001));};
        Envelope e{frames(a),frames(h),frames(d),frames(r),0,s*.01f,gate};
        e.off=std::max(0,length-e.release);
        // A long release must not suppress the attack of a short sample.
        e.off=std::max(e.off,std::min(e.attack,length/2));
        e.release=std::min(e.release,length-e.off);
        return e;
    }
    float beforeRelease(int age) const {
        if(age<attack) return float(age)/attack;
        int elapsed=age-attack-hold;
        if(elapsed<0) return 1;
        if(elapsed<decay) return 1+(sustain-1)*elapsed/decay;
        return sustain;
    }
    float value(int age) const {
        if(age<off) return beforeRelease(age);
        if(age-off>=release) return 0;
        return beforeRelease(off)*(1-float(age-off)/release);
    }
    void noteOff(int age) { if(gated) off=std::min(age,off); }
};
}
