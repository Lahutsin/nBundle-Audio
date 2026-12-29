#pragma once
#include "PluginProcessor.h"
#include "NBundleTheme.h"
#include "NBundleLookAndFeel.h"

namespace drumix {
class SampleBrowser final : public Component,private ListBoxModel,private Timer {
    struct Item {
        String name;
        File file;
        bool folder=false;
    };
    static constexpr int width=312, padX=14, innerW=width-2*padX;
    Processor& proc;
    nbundle::LookAndFeel dialSkin;
    TextButton choose{"Folder..."}, mapModeBtn{"2D MAP"}, swapSimilarBtn{"SIMILAR"};
    bool show2dMap=false;
    struct MapDot { String name; Sound sound; File file; float x=0.5f, y=0.5f; };
    std::vector<MapDot> mapDots;
    int hoveredDot=-1, selectedDot=-1;
    Slider volume;
    ListBox list{"Sample files",this};
    std::unique_ptr<FileChooser> chooser;
    std::vector<Item> items;
    ThreadPool jobs{1};
    struct Requests { std::atomic<unsigned> scan{0},preview{0}; };
    std::shared_ptr<Requests> requests=std::make_shared<Requests>();
    Sound current;
    int target=0;
    float progress=-1;
    String location,info;
    bool valid(int i) const {return i>=0 && i<int(items.size());}
    int getNumRows() override {return int(items.size());}
    void paintListBoxItem(int i,Graphics& g,int w,int h,bool selected) override {
        using namespace nbundle::theme;
        if(!valid(i)) return;
        auto& item=items[i];
        if(selected) {
            g.setColour(kGold.withAlpha(.15f));
            g.fillRoundedRectangle(1.f,1.f,float(w-2),float(h-2),4);
        }
        auto colour=selected?kGoldBright:item.folder?kSky:kTextMain;
        g.setColour(colour);
        int cy=h/2;
        if(item.folder) {
            g.fillRoundedRectangle(8.f,float(cy-3),13.f,8.f,1.5f);
            g.fillRoundedRectangle(8.f,float(cy-5),6.f,4.f,1.f);
        } else {
            g.setColour(selected?kGold:kTextMuted);
            for(int j=0;j<5;++j) {
                int bar[]={4,9,13,7,3};
                g.fillRect(8+3*j,(h-bar[j])/2,2,bar[j]);
            }
        }
        g.setColour(colour);
        g.setFont(Font(FontOptions(12.f,selected?Font::bold:Font::plain)));
        g.drawText(item.name,28,0,w-34,h,Justification::centredLeft,true);
    }
    void selectedRowsChanged(int row) override {
        if(valid(row)) audition(row);
    }
    void listBoxItemClicked(int row,const MouseEvent& e) override {
        if(!e.mods.isPopupMenu() && valid(row) && current) proc.listen(current);
    }
    void listBoxItemDoubleClicked(int row,const MouseEvent&) override {assign(row,target);}
    void returnKeyPressed(int row) override {assign(row,target);}
    var getDragSourceDescription(const SparseSet<int>& selection) override {
        int row=selection[0];
        if(valid(row) && !items[row].folder) return row;
        return {};
    }
    int countEntries() const {
        if(!items.empty() && items.front().folder && items.front().name=="..") return int(items.size())-1;
        return int(items.size());
    }
    void refresh() {
        silence();
        list.deselectAllRows();
        current.reset();
        list.updateContent();
        list.setVerticalPosition(0);
        if(proc.browserFolder==File()) info="Click Folder... to choose samples";
        else info=countEntries()==0?"No audio files in this folder":"Click to preview, drag to pad";
        rebuildMapDots();
        repaint();
    }
    void rebuildMapDots() {
        mapDots.clear();
        hoveredDot=-1; selectedDot=-1;
        // Always populate 2D Acoustic Map with the 32 factory drums (instant XLN XO space even with no external folder)
        const auto& fk=factoryKit();
        for(int i=0;i<count;++i) {
            if(fk[size_t(i)]) {
                const auto& s=fk[size_t(i)];
                mapDots.push_back({s->name, s, File(), s->brightness, s->decayNorm});
            }
        }
    }
    Rectangle<float> mapRect() const noexcept { return { float(padX), 122.f, float(innerW), 540.f }; }
    int hitTestDot(Point<float> pos) const noexcept {
        const auto r=mapRect().reduced(14.f, 22.f);
        int best=-1; float bestD=14.f;
        for(int i=0;i<int(mapDots.size());++i) {
            const float dx=r.getX()+mapDots[size_t(i)].x*r.getWidth();
            const float dy=r.getBottom()-mapDots[size_t(i)].y*r.getHeight();
            const float d=pos.getDistanceFrom({dx,dy});
            if(d<bestD) { bestD=d; best=i; }
        }
        return best;
    }
    void swapSimilarOnTarget() {
        if(mapDots.empty()) rebuildMapDots();
        auto cur=proc.sound(target);
        const float cx=cur?cur->brightness:0.5f;
        const float cy=cur?cur->decayNorm:0.5f;
        const String curName=cur?cur->name:String();
        int best=-1; float bestDist=1e9f;
        for(int i=0;i<int(mapDots.size());++i) {
            if(mapDots[size_t(i)].name==curName) continue;
            const float dx=mapDots[size_t(i)].x-cx;
            const float dy=mapDots[size_t(i)].y-cy;
            const float d=dx*dx+dy*dy;
            if(d<bestDist) { bestDist=d; best=i; }
        }
        if(best>=0 && onLoad) {
            selectedDot=best;
            onLoad(target, mapDots[size_t(best)].sound, mapDots[size_t(best)].file);
            repaint();
        }
    }
    void showFolder(File dir,bool persist=true) {
        auto token=++requests->scan;
        if(dir!=File() && !dir.isDirectory()) dir=File();
        proc.browserFolder=dir;
        if(persist) proc.saveBrowserSettings();
        items.clear();
        if(dir==File()) {
            location="No folder selected";
            refresh();
            return;
        }
        location=dir.getFileName();
        if(location.isEmpty()) location=dir.getFullPathName();
        auto parent=dir.getParentDirectory();
        bool hasParent=parent!=File() && parent!=dir;
        if(hasParent) items.push_back({"..",parent,true});
        refresh();
        info="Scanning folder...";
        jobs.addJob([safe=SafePointer<SampleBrowser>(this),dir,parent,hasParent,token,state=requests] {
            std::vector<Item> result;
            for(auto& entry:RangedDirectoryIterator(dir,false,"*",File::findFilesAndDirectories|File::ignoreHiddenFiles)) {
                if(token!=state->scan) return;
                auto file=entry.getFile();
                bool folder=entry.isDirectory();
                if(folder || file.hasFileExtension("wav;aif;aiff;flac"))
                    result.push_back({file.getFileName(),file,folder});
            }
            std::sort(result.begin(),result.end(),[](auto& a,auto& b) {
                if(a.folder!=b.folder) return a.folder;
                return a.name.compareNatural(b.name)<0;
            });
            if(hasParent) result.insert(result.begin(),Item{"..",parent,true});
            MessageManager::callAsync([safe,token,result=std::move(result)]() mutable {
                if(!safe || safe->requests->scan!=token) return;
                safe->items=std::move(result);
                safe->refresh();
            });
        });
    }
    void ready(Sound sound) {
        current=sound;
        info=current?String(current->data.getNumSamples()/double(current->rate),2)+" s  /  "+String(current->rate/1000.,1)+" kHz  /  "+(current->data.getNumChannels()==1?"Mono":"Stereo"):"Mono / stereo up to 12 s";
        proc.listen(current);
        repaint();
    }
    void audition(int row) {
        silence();
        current.reset();
        auto item=items[row];
        if(item.folder) {
            info=item.name==".."?"Double-click to go up":"Double-click to open folder";
            repaint();
            return;
        }
        info="Reading sound...";
        repaint();
        auto token=requests->preview.load();
        jobs.addJob([safe=SafePointer<SampleBrowser>(this),file=item.file,token,state=requests] {
            if(token!=state->preview) return;
            auto sound=Processor::readSample(file);
            MessageManager::callAsync([safe,sound,token] {
                if(safe && safe->requests->preview==token) safe->ready(sound);
            });
        });
    }
    void timerCallback() override {
        float position=proc.listenPosition.load();
        if(position!=progress) {progress=position;repaint(12,708,200,76);}
    }
public:
    std::function<void(int,Sound,File)> onLoad;
    explicit SampleBrowser(Processor& processor):proc(processor) {
        using namespace nbundle::theme;
        setSize(width,838);
        auto put=[this](Component& c,int x,int y,int w,int h=30) {
            addAndMakeVisible(c); c.setBounds(x,y,w,h);
        };
        put(choose,padX,55,114,28);
        put(mapModeBtn,padX+120,55,78,28);
        put(swapSimilarBtn,padX+204,55,80,28);
        mapModeBtn.setClickingTogglesState(true);
        mapModeBtn.getProperties().set("accent","42b8d4");
        mapModeBtn.setTooltip("Toggle XLN XO-style 2D Acoustic Sample Map (Brightness x Decay)");
        mapModeBtn.onClick=[this]{
            show2dMap=mapModeBtn.getToggleState();
            list.setVisible(!show2dMap);
            if(show2dMap && mapDots.empty()) rebuildMapDots();
            repaint();
        };
        swapSimilarBtn.getProperties().set("accent","eab354");
        swapSimilarBtn.setTooltip("Swap selected pad with the acoustically closest drum sample in 2D similarity space");
        swapSimilarBtn.onClick=[this]{ swapSimilarOnTarget(); };
        put(list,padX,122,innerW,540);
        list.setRowHeight(24);
        list.setColour(ListBox::backgroundColourId,kSurfaceWell);
        put(volume,220,714,76,102);
        volume.setName("Vol");
        volume.setLookAndFeel(&dialSkin);
        nbundle::configureRotary(volume,"eab354",false);
        volume.setRotaryParameters(1.22f*MathConstants<float>::pi,2.78f*MathConstants<float>::pi,true);
        volume.setRange(-60.0,12.0,0.1);
        volume.setValue(proc.previewDb.load(),dontSendNotification);
        volume.setDoubleClickReturnValue(true,-6.0);
        volume.setTextValueSuffix(" dB");
        volume.setTextBoxStyle(Slider::TextBoxBelow,false,76,24);
        volume.setColour(Slider::textBoxOutlineColourId,Colours::transparentBlack);
        volume.setColour(Slider::textBoxTextColourId,kTextMain);
        volume.onValueChange=[this] {
            proc.previewDb=float(volume.getValue());
            if(!volume.isMouseButtonDown()) proc.saveBrowserSettings();
        };
        volume.onDragEnd=[this]{proc.saveBrowserSettings();};
        choose.onClick=[this] {
            chooser=std::make_unique<FileChooser>("Choose a sample folder",proc.browserFolder);
            chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectDirectories,
                [safe=SafePointer<SampleBrowser>(this)](const FileChooser& c){
                    if(safe && c.getResult()!=File()) safe->showFolder(c.getResult());
                });
        };
        showFolder(proc.browserFolder,false);
        startTimerHz(25);
    }
    ~SampleBrowser() override {
        stopTimer();
        ++requests->scan;
        ++requests->preview;
        jobs.removeAllJobs(true, 1000);
        silence();
        list.setModel(nullptr);
        volume.setLookAndFeel(nullptr);
    }
    void silence() {++requests->preview;proc.listen({});}
    void setTarget(int pad) { target=pad; }
    void followImport(const File& file) {
        auto dir=file.isDirectory()?file:file.getParentDirectory();
        if(!dir.isDirectory()) return;
        if(dir==proc.browserFolder) {proc.saveBrowserSettings();return;}
        showFolder(dir,true);
    }
    void assign(int row,int pad) {
        if(!valid(row)) return;
        auto item=items[row];
        if(item.folder) {showFolder(item.file);return;}
        silence();
        if(onLoad) onLoad(pad,row==list.getSelectedRow()?current:Sound{},item.file);
    }
    void paint(Graphics& g) override {
        using namespace nbundle::theme;
        g.fillAll(kBgHeader);
        g.setColour(kCardBorder); g.fillRect(getWidth()-1,0,1,getHeight());
        auto label=[&](String s,int x,int y,int w,int size,Colour colour,bool bold=false,Justification align=Justification::centredLeft) {
            g.setFont(Font(FontOptions(float(size),bold?Font::bold:Font::plain)));
            g.setColour(colour);
            g.drawText(s,x,y,w,26,align,true);
        };
        label("Samples",padX,16,200,22,kGoldBright,true);
        label(String(countEntries()),width-padX-48,16,48,15,kTextMuted,false,Justification::centredRight);
        label(location,padX+1,92,innerW-2,14,kTextMain,true);
        int row=list.getSelectedRow();
        label(valid(row)?items[row].name:"Preview",padX+1,682,194,14,kTextMain,true);
        nbundle::theme::drawOledFrame(g, Rectangle<float>(float(padX),712.f,196.f,68.f), kGold, 6.f);
        const int waveW=184;
        if(current) for(int x=0;x<waveW;++x) {
            float h=jlimit(1.f,56.f,64*current->peaks[x*320/waveW]);
            g.setColour(x<progress*waveW?kGold:kEmerald);
            g.fillRect(float(x+padX+6),746-h/2,1.f,h);
        }
        label(info,padX+1,788,196,12,kTextMuted);
        g.setColour(kSurfaceWell);
        g.fillRoundedRectangle(218.f,682.f,80.f,142.f,8.f);
        label("Vol",218,688,80,15,kTextMain,true,Justification::centred);

        if(show2dMap) {
            const auto mr=mapRect();
            nbundle::theme::drawOledFrame(g, mr, kCyan, 6.f);
            // Subtle acoustic quadrant grid
            g.setColour(kCardBorder.withAlpha(0.32f));
            g.drawHorizontalLine(roundToInt(mr.getCentreY()), mr.getX()+6.f, mr.getRight()-6.f);
            g.drawVerticalLine(roundToInt(mr.getCentreX()), mr.getY()+6.f, mr.getBottom()-6.f);

            g.setFont(Font(FontOptions(9.f,Font::bold)));
            g.setColour(kTextDim.withAlpha(0.75f));
            g.drawText("DARK / SUB", int(mr.getX())+8, int(mr.getBottom())-16, 80, 12, Justification::centredLeft);
            g.drawText("BRIGHT / AIR", int(mr.getRight())-88, int(mr.getBottom())-16, 80, 12, Justification::centredRight);
            g.drawText("LONG TAIL", int(mr.getX())+8, int(mr.getY())+6, 80, 12, Justification::centredLeft);
            g.drawText("XO 2D MAP", int(mr.getRight())-88, int(mr.getY())+6, 80, 12, Justification::centredRight);

            const auto inner=mr.reduced(14.f, 22.f);
            for(int i=0;i<int(mapDots.size());++i) {
                const auto& d=mapDots[size_t(i)];
                const float x=inner.getX()+d.x*inner.getWidth();
                const float y=inner.getBottom()-d.y*inner.getHeight();
                const Colour col=d.x<0.32f?kAmber:(d.x<0.65f?kGold:kCyan);
                const bool sel=(i==selectedDot);
                const bool hov=(i==hoveredDot);
                const float rad=sel?6.5f:(hov?5.8f:4.4f);
                g.setColour(col.withAlpha(sel?0.35f:0.18f));
                g.fillEllipse(x-rad-3.f,y-rad-3.f,(rad+3.f)*2.f,(rad+3.f)*2.f);
                g.setColour(sel?kTextMain:col);
                g.fillEllipse(x-rad,y-rad,rad*2.f,rad*2.f);
            }
            const int showIdx=(hoveredDot>=0)?hoveredDot:selectedDot;
            if(showIdx>=0 && showIdx<int(mapDots.size())) {
                const auto& d=mapDots[size_t(showIdx)];
                const auto badge=Rectangle<float>(mr.getX()+10.f, mr.getBottom()-38.f, mr.getWidth()-20.f, 18.f);
                g.setColour(Colour::fromRGBA(14,17,24,225));
                g.fillRoundedRectangle(badge,4.f);
                g.setColour(kGoldBright);
                g.setFont(Font(FontOptions(10.5f,Font::bold)));
                g.drawFittedText(d.name+"  (DBL-CLICK -> PAD)", badge.toNearestInt().reduced(6,0), Justification::centred, 1);
            }
        }
    }
    void mouseMove(const MouseEvent& e) override {
        if(!show2dMap) return;
        const int hit=hitTestDot(e.position);
        if(hit!=hoveredDot) { hoveredDot=hit; repaint(mapRect().toNearestInt()); }
    }
    void mouseDown(const MouseEvent& e) override {
        if(!show2dMap) return;
        const int hit=hitTestDot(e.position);
        if(hit>=0 && hit<int(mapDots.size())) {
            selectedDot=hit;
            if(mapDots[size_t(hit)].sound) ready(mapDots[size_t(hit)].sound);
            repaint(mapRect().toNearestInt());
        }
    }
    void mouseDoubleClick(const MouseEvent& e) override {
        if(!show2dMap) return;
        const int hit=hitTestDot(e.position);
        if(hit>=0 && hit<int(mapDots.size()) && onLoad) {
            selectedDot=hit;
            onLoad(target, mapDots[size_t(hit)].sound, mapDots[size_t(hit)].file);
            repaint(mapRect().toNearestInt());
        }
    }
};
}
