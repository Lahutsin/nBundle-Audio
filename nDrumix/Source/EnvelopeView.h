#pragma once
#include "PluginProcessor.h"
#include "NBundleTheme.h"

namespace drumix {
// A square-root time axis leaves room for editing short drum transients.
class EnvelopeView final : public Component {
    Pad* pad=nullptr;
    float duration=0;
    std::array<Point<float>,4> dots{};
    RangedAudioParameter *horizontal=nullptr,*vertical=nullptr;
    int dragging=-1;
    float initial=0,initialLevel=0,initialX=0,playhead=-1,gateOff=1;
    static constexpr float left=14,width=434,top=13,height=84;
    float xAt(float time) const { return left+width*std::sqrt(time/duration); }
    float timeAt(float x) const {return duration*std::pow(jlimit(0.f,1.f,(x-left)/width),2.f);}
    void finish() {
        if(horizontal) horizontal->endChangeGesture();
        if(vertical) vertical->endChangeGesture();
        horizontal=vertical=nullptr;
        dragging=-1;
    }
public:
    ~EnvelopeView() override {finish();}
    void bind(Pad& p) { finish();pad=&p;repaint(); }
    void enable() {
        if(pad && !pad->ampEnabled->get()) {
            pad->ampEnabled->beginChangeGesture();
            *pad->ampEnabled=true;
            pad->ampEnabled->endChangeGesture();
        }
    }
    void paint(Graphics& g) override {
        using namespace nbundle::theme;
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(getLocalBounds().toFloat(),6);
        if(!pad || duration<=0) return;
        auto e=pad->envelope(10000,roundToInt(duration*10));
        auto programmed=e;
        if(e.gated && dragging<0) e.noteOff(roundToInt(duration*10*gateOff));
        auto yAt=[&](float ms){return top+height*(1-e.value(roundToInt(ms*10)));};
        const float release=programmed.off*.1f;
        const float a=pad->attack->get(),h=a+pad->hold->get(),d=h+pad->fall->get();
        auto colour=pad->ampEnabled->get()?kGold:kTextMuted;
        g.setColour(kCardBorder);
        for(int j=0;j<=4;++j) g.drawHorizontalLine(int(top+j*height/4),left,left+width);
        for(float t:{1.f,10.f,50.f,100.f,250.f,500.f,1000.f,2000.f,5000.f,10000.f})
            if(t<duration) g.drawVerticalLine(roundToInt(xAt(t)),top,top+height);
        Path line;
        line.startNewSubPath(left,top+height);
        for(int i=0;i<=int(width);++i) line.lineTo(left+i,yAt(timeAt(left+i)));
        Path fill=line;
        fill.lineTo(left+width,top+height);
        fill.closeSubPath();
        g.setGradientFill(ColourGradient(colour.withAlpha(.32f),0,top,colour.withAlpha(.03f),0,top+height,false));
        g.fillPath(fill);
        g.setColour(colour);
        g.strokePath(line,PathStrokeType(2));
        const float points[]={a,h,d,release};
        const char* labels[]={"A","H","D / S","R"};
        float previous=-50;
        for(int j=0;j<4;++j) {
            float t=points[j];
            if(t>duration || (j<3 && t>release)) {dots[j]={-100,-100};continue;}
            float x=xAt(t),y=top+height*(1-programmed.beforeRelease(roundToInt(t*10)));
            dots[j]={x,y};
            g.setColour(j==3?kEmerald:colour);
            g.fillEllipse(x-5,y-5,10,10);
            g.setColour(kSurfaceWell);
            g.fillEllipse(x-2,y-2,4,4);
            if(x-previous>29 && x<left+width-60) {
                g.setColour(kTextMain);
                g.setFont(Font(FontOptions(12,Font::bold)));
                g.drawText(labels[j],int(x)-17,101,36,18,Justification::centred);
                previous=x;
            }
        }
        if(playhead>=0) {
            auto x=xAt(duration*playhead);
            g.setColour(kTextMain.withAlpha(.7f));
            g.drawVerticalLine(roundToInt(x),top,top+height);
            g.fillEllipse(x-3,yAt(duration*playhead)-3,6,6);
        }
        g.setColour(kTextMuted);
        g.setFont(Font(FontOptions(12)));
        g.drawText(String(duration,1)+" ms",359,101,92,18,Justification::centredRight);
    }
    void setDuration(float ms) {
        if(pad && (playhead!=pad->playhead.load() || gateOff!=pad->gateOff.load())) {
            playhead=pad->playhead.load();
            gateOff=pad->gateOff.load();
            repaint();
        }
        if(dragging<0 && duration!=ms) {duration=ms;repaint();}
    }
    void mouseDown(const MouseEvent& event) override {
        if(!pad || duration<=0) return;
        float best=16;
        for(int i=0;i<4;++i) {
            auto distance=dots[i].getDistanceFrom(event.position);
            if(distance<best) {dragging=i;best=distance;}
        }
        if(dragging<0) return;
        enable();
        AudioParameterFloat* params[]={pad->attack,pad->hold,pad->fall,pad->tail};
        horizontal=params[dragging];
        initial=params[dragging]->get();
        initialX=dots[dragging].x;
        if(dragging==3) initial=duration-timeAt(initialX);
        horizontal->beginChangeGesture();
        if(dragging==2) {
            vertical=pad->sustain;
            initialLevel=pad->sustain->get();
            vertical->beginChangeGesture();
        }
    }
    void mouseDrag(const MouseEvent& event) override {
        if(!horizontal) return;
        float delta=timeAt(initialX+event.getDistanceFromDragStartX())-timeAt(initialX);
        float ms=initial+(dragging==3?-delta:delta);
        horizontal->setValueNotifyingHost(horizontal->convertTo0to1(jlimit(0.f,5000.f,ms)));
        if(vertical) vertical->setValueNotifyingHost(jlimit(0.f,1.f,initialLevel*.01f-event.getDistanceFromDragStartY()/height));
        repaint();
    }
    void mouseUp(const MouseEvent&) override {finish();}
};
}
