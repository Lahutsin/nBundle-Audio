#pragma once
#include "PluginProcessor.h"
namespace drumix {
// Synthesised once per loaded binary, shared by every instance.
inline Sound makeDrum(int index) {
    static constexpr const char* names[]={
        "Deep Kick","Dry Snare","Closed Hat","Open Hat","Clap","Low Tom","Mid Tom","High Tom",
        "Punch Kick","Rim","Pedal Hat","Ride","Shaker","Cowbell","Wood","Crash",
        "Sub Kick","Snap","Tick","Splash","Noise Clap","Conga","Bongo","Clave",
        "Short Kick","Brush","Metal","Tambourine","Click","Zap","Drop","Air"};
    auto s=std::make_shared<Sample>();
    s->name=names[index];
    s->factory=index;
    const int row=index/8, col=index%8;
    const float length[]={.75f,.39f,.105f,1.15f,.34f,.49f,.42f,.38f,
        .36f,.12f,.15f,1.45f,.18f,.44f,.16f,1.9f,
        1.25f,.16f,.065f,.71f,.48f,.34f,.27f,.108f,
        .22f,.53f,.24f,.46f,.053f,.38f,.64f,1.32f};
    float duration=length[index];
    s->data.setSize(1,int(duration*s->rate));
    Random rng(34137+index);
    float phase=0,previous=0;
    for(int i=0;i<s->data.getNumSamples();++i) {
        float t=float(i)/s->rate, env=std::exp(-6*t/duration);
        float noise=rng.nextFloat()*2-1, high=(noise-previous)*.5f;
        previous=noise;
        auto sine=[t](float hz){return std::sin(MathConstants<float>::twoPi*hz*t);};
        float v=0;
        if(col==0) {
            float base[]={49,67,38,81};
            phase+=(base[row]+(140+row*43)*std::exp(-t*(46+row*18)))/s->rate;
            v=.86f*std::sin(MathConstants<float>::twoPi*phase)+.14f*noise*std::exp(-320*t);
        } else if(col==1) {
            v=(row==3?.12f:.5f)*sine(184+row*73)*std::exp(-17*t)+.56f*noise;
        } else if(col==2 || col==3 || index==15 || index==31 || index==12) {
            v=.62f*high+.09f*(sine(3211+index*90)+sine(7411+index*38));
            if(index==31) v*=t*9;
        } else if(index==4 || index==20) {
            v=noise*(.36f+(t<.045f?.6f*std::exp(-145*std::fmod(t,.015f)):0));
        } else if(index==13) {
            v=.4f*(sine(540)+sine(803));
        } else {
            float hz[]={0,0,0,0,0,108,147,202,0,0,0,0,0,0,597,0,
                0,0,0,0,0,235,336,1062,0,0,0,0,1650,180,62,0};
            phase+=hz[index]*(1+(row==3?5.f:.36f)*std::exp(-35*t))/s->rate;
            v=.67f*std::sin(MathConstants<float>::twoPi*phase)+.18f*sine(hz[index]*1.68f);
        }
        s->data.setSample(0,i,v*env*std::min(1.f,t*3000)*std::min(1.f,(duration-t)*500));
    }
    s->analyse();
    return s;
}
}
