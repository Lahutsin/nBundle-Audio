#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <set>
#include <vector>
#include "NBundleTheme.h"

namespace nbundle
{
struct PresetEntry
{
    juce::String key;
    juce::String name;
    juce::String category;
    bool isUser { false };
    int factoryIndex { -1 };
    juce::File file;
};

// Strips optional leading numeric ordering prefixes like "01_Mastering" or "02 Mix Bus" for clean UI display.
inline juce::String cleanCategoryName(const juce::String& raw)
{
    auto s = raw.trim();
    if (s.length() >= 3 && juce::CharacterFunctions::isDigit(s[0]) && juce::CharacterFunctions::isDigit(s[1])
        && (s[2] == ' ' || s[2] == '_' || s[2] == '-'))
    {
        s = s.substring(3).trim();
    }
    return s.replaceCharacter('_', ' ');
}

// Unified nSynth-style overlay preset browser for nBundle Audio plugins.
// Single click auditions/loads a preset immediately; double-click or Enter loads and closes.
class PresetBrowser : public juce::Component,
                      private juce::ListBoxModel,
                      private juce::TextEditor::Listener,
                      private juce::KeyListener
{
public:
    struct Adapter
    {
        juce::String pluginName;
        juce::String filePatterns { "*.xml" };
        std::function<std::vector<PresetEntry>()> listPresets;
        std::function<juce::String()> getCurrentKey;
        std::function<bool(const PresetEntry&, juce::String& statusOut)> loadPreset;
        std::function<void()> onSaveAs;
        std::function<void()> onInit;
        std::function<bool(const juce::File&, juce::String& statusOut)> importPreset;
        std::function<juce::File()> getUserDirectory;
        std::function<void()> onPresetChanged;
        std::function<bool(const PresetEntry&, juce::String& statusOut)> deletePreset;
        std::function<bool(const PresetEntry&, const juce::String& newName, juce::String& statusOut)> renamePreset;
    };

    static inline const juce::String kFavouritesCategory { "Favourites" };
    static inline const juce::String kUserCategory       { "User" };

    explicit PresetBrowser(Adapter adapterIn)
        : adapter(std::move(adapterIn))
    {
        setWantsKeyboardFocus(true);
        setInterceptsMouseClicks(true, true);
        loadFavourites();

        titleLabel.setText(adapter.pluginName + "  PRESET BROWSER", juce::dontSendNotification);
        titleLabel.setFont(juce::Font(juce::FontOptions(12.5f, juce::Font::bold)));
        titleLabel.setColour(juce::Label::textColourId, theme::kGold);
        titleLabel.setJustificationType(juce::Justification::centredLeft);
        addAndMakeVisible(titleLabel);

        search.setTextToShowWhenEmpty("Search preset name or category...", theme::kTextMuted);
        search.setFont(juce::Font(juce::FontOptions(13.5f)));
        search.setColour(juce::TextEditor::backgroundColourId, theme::kSurfaceWell);
        search.setColour(juce::TextEditor::outlineColourId, theme::kCardBorder);
        search.setColour(juce::TextEditor::focusedOutlineColourId, theme::kGold);
        search.setColour(juce::TextEditor::textColourId, theme::kTextMain);
        search.setIndents(8, 5);
        search.setSelectAllWhenFocused(true);
        search.addListener(this);
        search.addKeyListener(this);
        addAndMakeVisible(search);

        closeButton.setButtonText("CLOSE");
        closeButton.onClick = [this] { close(); };
        addAndMakeVisible(closeButton);

        categories = std::make_unique<CategoryList>(*this);
        addAndMakeVisible(*categories);

        list.setModel(this);
        list.setRowHeight(kRowHeight);
        list.setColour(juce::ListBox::backgroundColourId, theme::kSurfaceWell);
        list.setColour(juce::ListBox::outlineColourId, theme::kCardBorder);
        list.setOutlineThickness(1);
        list.setWantsKeyboardFocus(true);
        list.getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, theme::kBorderLight);
        addAndMakeVisible(list);

        status.setFont(juce::Font(juce::FontOptions(11.5f)));
        status.setColour(juce::Label::textColourId, theme::kTextMuted);
        addAndMakeVisible(status);

        if (adapter.onInit)
        {
            initButton.setButtonText("INIT");
            initButton.onClick = [this]
            {
                if (adapter.onInit)
                {
                    adapter.onInit();
                    status.setText("Reset to default.", juce::dontSendNotification);
                    updateCurrentRow();
                    list.repaint();
                    if (adapter.onPresetChanged)
                        adapter.onPresetChanged();
                }
            };
            addAndMakeVisible(initButton);
        }

        saveButton.setButtonText("SAVE AS...");
        saveButton.onClick = [this]
        {
            if (adapter.onSaveAs)
                adapter.onSaveAs();
        };
        addAndMakeVisible(saveButton);

        importButton.setButtonText("IMPORT...");
        importButton.onClick = [this] { importFile(); };
        addAndMakeVisible(importButton);

        folderButton.setButtonText("OPEN FOLDER");
        folderButton.onClick = [this]
        {
            if (adapter.getUserDirectory)
            {
                auto dir = adapter.getUserDirectory();
                dir.createDirectory();
                dir.revealToUser();
            }
        };
        addAndMakeVisible(folderButton);

        refreshButton.setButtonText("RESCAN");
        refreshButton.onClick = [this] { refresh(); };
        addAndMakeVisible(refreshButton);
    }

    ~PresetBrowser() override
    {
        search.removeKeyListener(this);
        search.removeListener(this);
        list.setModel(nullptr);
    }

    void open()
    {
        refresh();
        setVisible(true);
        toFront(false);
        syncSelectionToCurrent(true);
        search.grabKeyboardFocus();
    }

    void close()
    {
        setVisible(false);
        if (onClosed)
            onClosed();
    }

    bool isOpen() const noexcept { return isVisible(); }

    void refresh()
    {
        if (adapter.listPresets)
            allEntries = adapter.listPresets();
        else
            allEntries.clear();

        rebuild(false, true);
        status.setText(juce::String(allEntries.size()) + " presets available.", juce::dontSendNotification);
    }

    void step(int delta)
    {
        if (allEntries.empty())
            refresh();

        if (allEntries.empty())
            return;

        // If the browser is open, step through the currently visible filtered list.
        // If closed, step through all presets (or current category if any).
        std::vector<int> pool;
        if (isOpen() && !visible.empty())
        {
            pool = visible;
        }
        else
        {
            pool.reserve(allEntries.size());
            for (int i = 0; i < static_cast<int>(allEntries.size()); ++i)
                pool.push_back(i);
        }

        if (pool.empty())
            return;

        const auto curKey = adapter.getCurrentKey ? adapter.getCurrentKey() : juce::String();
        int pos = -1;
        for (int i = 0; i < static_cast<int>(pool.size()); ++i)
        {
            if (allEntries[static_cast<size_t>(pool[static_cast<size_t>(i)])].key == curKey)
            {
                pos = i;
                break;
            }
        }

        const int count = static_cast<int>(pool.size());
        const int nextPos = (pos < 0)
            ? (delta >= 0 ? 0 : count - 1)
            : ((pos + delta) % count + count) % count;

        const auto& entry = allEntries[static_cast<size_t>(pool[static_cast<size_t>(nextPos)])];
        loadEntry(entry);
        if (isOpen())
            syncSelectionToCurrent(true);
    }

    std::function<void()> onClosed;

    void paint(juce::Graphics& g) override
    {
        using namespace theme;
        g.fillAll(juce::Colours::black.withAlpha(0.68f));

        const auto panel = getPanelBounds().toFloat();
        g.setColour(kBgObsidian);
        g.fillRoundedRectangle(panel, 10.0f);

        // Top subtle sheen
        g.setGradientFill(juce::ColourGradient(kCardTop.withAlpha(0.45f), panel.getX(), panel.getY(),
                                               kBgObsidian, panel.getX(), panel.getY() + 48.0f, false));
        g.fillRoundedRectangle(panel.withHeight(48.0f), 10.0f);

        g.setColour(kGold.withAlpha(0.70f));
        g.drawRoundedRectangle(panel.reduced(0.5f), 10.0f, 1.3f);

        // Subtle divider below header and above footer
        const auto inner = getPanelBounds().reduced(14);
        g.setColour(kCardBorder);
        g.drawHorizontalLine(inner.getY() + 36, static_cast<float>(inner.getX()), static_cast<float>(inner.getRight()));
        g.drawHorizontalLine(inner.getBottom() - 34, static_cast<float>(inner.getX()), static_cast<float>(inner.getRight()));
    }

    void resized() override
    {
        auto area = getPanelBounds().reduced(14);

        // Top bar
        auto top = area.removeFromTop(30);
        titleLabel.setBounds(top.removeFromLeft(185));
        top.removeFromLeft(8);
        closeButton.setBounds(top.removeFromRight(76));
        top.removeFromRight(8);
        search.setBounds(top);

        area.removeFromTop(12);

        // Bottom bar
        auto bottom = area.removeFromBottom(28);
        const int btnGap = 6;
        refreshButton.setBounds(bottom.removeFromRight(74));
        bottom.removeFromRight(btnGap);
        folderButton.setBounds(bottom.removeFromRight(102));
        bottom.removeFromRight(btnGap);
        importButton.setBounds(bottom.removeFromRight(82));
        bottom.removeFromRight(btnGap);
        saveButton.setBounds(bottom.removeFromRight(84));
        if (adapter.onInit)
        {
            bottom.removeFromRight(btnGap);
            initButton.setBounds(bottom.removeFromRight(62));
        }
        bottom.removeFromRight(10);
        status.setBounds(bottom);

        area.removeFromBottom(12);

        // Sidebar + list
        const int sidebarW = juce::jlimit(155, 200, area.getWidth() / 4);
        categories->setBounds(area.removeFromLeft(sidebarW));
        area.removeFromLeft(10);
        list.setBounds(area);
        if (renameOverlay != nullptr)
            renameOverlay->setBounds(getLocalBounds());
    }

    bool keyPressed(const juce::KeyPress& key) override
    {
        if (key == juce::KeyPress::escapeKey)
        {
            close();
            return true;
        }
        return false;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!getPanelBounds().contains(e.getPosition()))
            close();
    }

private:
    static constexpr int kStarWidth = 28;
    static constexpr int kRowHeight = 27;
    static constexpr int kCategoryRowHeight = 28;

    static void drawStar(juce::Graphics& g, juce::Rectangle<float> area, bool filled)
    {
        juce::Path star;
        star.addStar(area.getCentre(), 5, area.getWidth() * 0.22f, area.getWidth() * 0.5f, 0.0f);
        if (filled)
        {
            g.setColour(theme::kGold);
            g.fillPath(star);
        }
        else
        {
            g.setColour(theme::kTextMuted.withAlpha(0.55f));
            g.strokePath(star, juce::PathStrokeType(1.1f));
        }
    }

    class CategoryList final : public juce::ListBox,
                               private juce::ListBoxModel
    {
    public:
        explicit CategoryList(PresetBrowser& browser)
            : juce::ListBox("Categories"), owner(browser)
        {
            setModel(this);
            setRowHeight(kCategoryRowHeight);
            setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
            setWantsKeyboardFocus(false);
        }

        ~CategoryList() override
        {
            setModel(nullptr);
        }

        void rebuild()
        {
            items.clear();
            counts.clear();

            items.push_back({ {}, "All Presets" });
            items.push_back({ kFavouritesCategory, kFavouritesCategory });

            juce::StringArray factoryCats;
            for (const auto& e : owner.allEntries)
            {
                if (!e.isUser && e.category.isNotEmpty() && !factoryCats.contains(e.category))
                    factoryCats.add(e.category);
            }
            for (const auto& c : factoryCats)
                items.push_back({ c, c });

            items.push_back({ kUserCategory, kUserCategory });

            for (const auto& item : items)
                counts.push_back(owner.countCategory(item.id));

            updateContent();
            repaint();
        }

        int getNumRows() override { return static_cast<int>(items.size()); }

        void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool) override
        {
            if (!juce::isPositiveAndBelow(row, static_cast<int>(items.size())))
                return;

            using namespace theme;
            const auto& item = items[static_cast<size_t>(row)];
            const bool isCurrent = (item.id == owner.category);
            auto r = juce::Rectangle<int>(0, 0, width, height).reduced(2, 2).toFloat();

            if (isCurrent)
            {
                g.setColour(kGold.withAlpha(0.18f));
                g.fillRoundedRectangle(r, 4.0f);
                g.setColour(kGold);
                g.fillRoundedRectangle(r.withWidth(3.0f), 1.5f);
            }

            auto text = r.reduced(10.0f, 0.0f);
            if (item.id == kFavouritesCategory)
            {
                drawStar(g, text.removeFromLeft(14.0f).withSizeKeepingCentre(12.5f, 12.5f), true);
                text.removeFromLeft(6.0f);
            }

            const int count = counts[static_cast<size_t>(row)];
            g.setColour(count > 0 || isCurrent ? kTextMain : kTextMuted);
            g.setFont(juce::Font(juce::FontOptions(12.5f, isCurrent ? juce::Font::bold : juce::Font::plain)));
            g.drawFittedText(item.label, text.withTrimmedRight(28).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);

            g.setColour(kTextMuted);
            g.setFont(juce::Font(juce::FontOptions(11.0f)));
            g.drawText(juce::String(count), text.toNearestInt(), juce::Justification::centredRight);

            if (row == 1 || row == static_cast<int>(items.size()) - 2)
            {
                g.setColour(kCardBorder);
                g.drawHorizontalLine(height - 1, 6.0f, static_cast<float>(width) - 6.0f);
            }
        }

        void listBoxItemClicked(int row, const juce::MouseEvent&) override
        {
            if (juce::isPositiveAndBelow(row, static_cast<int>(items.size())))
                owner.setCategory(items[static_cast<size_t>(row)].id);
        }

    private:
        struct Item { juce::String id, label; };
        PresetBrowser& owner;
        std::vector<Item> items;
        std::vector<int> counts;
    };

    juce::Rectangle<int> getPanelBounds() const
    {
        const int marginX = juce::jmax(20, getWidth() / 12);
        const int marginY = juce::jmax(16, getHeight() / 14);
        const int maxW = juce::jmin(920, getWidth() - marginX * 2);
        const int maxH = juce::jmin(560, getHeight() - marginY * 2);
        return getLocalBounds().withSizeKeepingCentre(maxW, maxH);
    }

    int countCategory(const juce::String& cat) const
    {
        if (cat.isEmpty())
            return static_cast<int>(allEntries.size());
        int n = 0;
        for (const auto& e : allEntries)
        {
            if (cat == kFavouritesCategory)
            {
                if (isFavourite(e.key)) ++n;
            }
            else if (cat == kUserCategory)
            {
                if (e.isUser) ++n;
            }
            else if (!e.isUser && e.category == cat)
            {
                ++n;
            }
        }
        return n;
    }

    void setCategory(const juce::String& newCategory)
    {
        if (category == newCategory)
            return;
        category = newCategory;
        categories->repaint();
        rebuild(false, false);
        syncSelectionToCurrent(true);
    }

    void rebuild(bool keepScrollPosition, bool recountCategories)
    {
        const double scrollY = keepScrollPosition ? list.getVerticalPosition() : 0.0;
        const auto query = search.getText().trim().toLowerCase();

        visible.clear();
        for (int i = 0; i < static_cast<int>(allEntries.size()); ++i)
        {
            const auto& e = allEntries[static_cast<size_t>(i)];

            if (category == kFavouritesCategory && !isFavourite(e.key))
                continue;
            if (category == kUserCategory && !e.isUser)
                continue;
            if (category.isNotEmpty() && category != kFavouritesCategory && category != kUserCategory
                && (e.isUser || e.category != category))
                continue;

            if (query.isNotEmpty())
            {
                const auto hay = (e.name + " " + e.category + (e.isUser ? " user" : " factory")).toLowerCase();
                if (!hay.contains(query))
                    continue;
            }

            visible.push_back(i);
        }

        if (recountCategories)
            categories->rebuild();

        updateCurrentRow();
        list.updateContent();
        if (keepScrollPosition)
            list.setVerticalPosition(scrollY);
        list.repaint();
    }

    void updateCurrentRow()
    {
        currentRow = -1;
        const auto curKey = adapter.getCurrentKey ? adapter.getCurrentKey() : juce::String();
        if (curKey.isEmpty())
            return;

        for (int i = 0; i < static_cast<int>(visible.size()); ++i)
        {
            if (allEntries[static_cast<size_t>(visible[static_cast<size_t>(i)])].key == curKey)
            {
                currentRow = i;
                break;
            }
        }
    }

    void syncSelectionToCurrent(bool scrollToIt)
    {
        updateCurrentRow();
        syncing = true;
        if (currentRow >= 0)
        {
            list.selectRow(currentRow, false, true);
            if (scrollToIt)
                list.scrollToEnsureRowIsOnscreen(currentRow);
        }
        else
        {
            list.deselectAllRows();
        }
        syncing = false;
        list.repaint();
    }

    bool loadEntry(const PresetEntry& entry)
    {
        if (!adapter.loadPreset)
            return false;
        juce::String msg;
        const bool ok = adapter.loadPreset(entry, msg);
        if (ok)
        {
            status.setText(msg.isNotEmpty() ? msg : ("Loaded: " + entry.name + " (" + entry.category + ")"),
                           juce::dontSendNotification);
            updateCurrentRow();
            list.repaint();
            if (adapter.onPresetChanged)
                adapter.onPresetChanged();
        }
        else if (msg.isNotEmpty())
        {
            status.setText(msg, juce::dontSendNotification);
        }
        return ok;
    }

    void importFile()
    {
        const auto startDir = adapter.getUserDirectory ? adapter.getUserDirectory()
                                                       : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        chooser = std::make_unique<juce::FileChooser>("Import " + adapter.pluginName + " Preset",
                                                      startDir,
                                                      adapter.filePatterns);
        juce::Component::SafePointer<PresetBrowser> safeThis(this);
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safeThis](const juce::FileChooser& fc)
                             {
                                 if (safeThis == nullptr)
                                     return;
                                 const auto file = fc.getResult();
                                 if (!file.existsAsFile())
                                     return;

                                 juce::String msg;
                                 if (safeThis->adapter.importPreset && safeThis->adapter.importPreset(file, msg))
                                 {
                                     safeThis->refresh();
                                     safeThis->syncSelectionToCurrent(true);
                                     safeThis->status.setText(msg.isNotEmpty() ? msg : ("Imported: " + file.getFileNameWithoutExtension()),
                                                              juce::dontSendNotification);
                                     if (safeThis->adapter.onPresetChanged)
                                         safeThis->adapter.onPresetChanged();
                                 }
                                 else
                                 {
                                     safeThis->status.setText(msg.isNotEmpty() ? msg : "Could not import preset file.",
                                                              juce::dontSendNotification);
                                 }
                             });
    }

    // Favourites persistence
    juce::File getFavouritesFile() const
    {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile("nBundle Audio")
            .getChildFile(adapter.pluginName)
            .getChildFile("favourites.txt");
    }

    void loadFavourites()
    {
        favourites.clear();
        const auto file = getFavouritesFile();
        if (!file.existsAsFile())
            return;
        juce::StringArray lines;
        file.readLines(lines);
        for (const auto& l : lines)
            if (l.trim().isNotEmpty())
                favourites.insert(l.trim());
    }

    void saveFavourites() const
    {
        const auto file = getFavouritesFile();
        file.getParentDirectory().createDirectory();
        juce::StringArray lines;
        for (const auto& k : favourites)
            lines.add(k);
        file.replaceWithText(lines.joinIntoString("\n"));
    }

    bool isFavourite(const juce::String& key) const { return favourites.count(key) > 0; }

    void toggleFavourite(const juce::String& key)
    {
        if (favourites.count(key) > 0)
            favourites.erase(key);
        else
            favourites.insert(key);
        saveFavourites();
        rebuild(true, true);
    }

    // ListBoxModel overrides
    int getNumRows() override { return static_cast<int>(visible.size()); }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
            return;

        using namespace theme;
        const auto& entry = allEntries[static_cast<size_t>(visible[static_cast<size_t>(row)])];
        const bool isCurrent = (row == currentRow);

        if (isCurrent)
        {
            g.setColour(kGold.withAlpha(0.18f));
            g.fillRect(0, 0, width, height);
            g.setColour(kGold);
            g.fillRect(0, 2, 3, height - 4);
        }
        else if (selected)
        {
            g.setColour(kCardTop);
            g.fillRect(0, 0, width, height);
        }
        else if (row % 2 == 1)
        {
            g.setColour(juce::Colours::white.withAlpha(0.02f));
            g.fillRect(0, 0, width, height);
        }

        auto area = juce::Rectangle<int>(0, 0, width, height);
        const auto starArea = area.removeFromLeft(kStarWidth).toFloat().withSizeKeepingCentre(13.0f, 13.0f);
        drawStar(g, starArea, isFavourite(entry.key));

        // Category label on the right
        auto catArea = area.removeFromRight(124).reduced(8, 0);
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.setColour(entry.isUser ? kGold.withAlpha(0.85f) : kTextMuted);
        g.drawFittedText(entry.isUser ? "User" : entry.category, catArea, juce::Justification::centredRight, 1, 0.8f);

        // Preset name
        g.setFont(juce::Font(juce::FontOptions(13.0f, isCurrent ? juce::Font::bold : juce::Font::plain)));
        g.setColour(isCurrent ? kTextMain : kTextMain.withAlpha(0.90f));
        g.drawFittedText(entry.name, area.reduced(4, 0), juce::Justification::centredLeft, 1, 0.8f);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent& e) override
    {
        if (!juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
            return;

        const auto entry = allEntries[static_cast<size_t>(visible[static_cast<size_t>(row)])];
        if (e.mods.isRightButtonDown())
        {
            showRowContextMenu(entry);
            return;
        }

        if (e.x < kStarWidth)
        {
            toggleFavourite(entry.key);
            return;
        }

        if (row != currentRow)
            loadEntry(entry);
    }

    void showRowContextMenu(const PresetEntry& entry)
    {
        juce::PopupMenu menu;
        const bool fav = isFavourite(entry.key);
        menu.addItem(1, fav ? "Remove from Favourites" : "Add to Favourites");
        const bool canManage = entry.isUser && (adapter.deletePreset || entry.file.existsAsFile());
        if (canManage)
        {
            menu.addSeparator();
            menu.addItem(2, "Rename User Preset...");
            menu.addItem(3, "Delete User Preset");
        }

        juce::Component::SafePointer<PresetBrowser> safeThis(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&list),
                           [safeThis, entry](int result)
                           {
                               if (safeThis == nullptr || result == 0)
                                   return;
                               if (result == 1)
                                   safeThis->toggleFavourite(entry.key);
                               else if (result == 2)
                                   safeThis->promptRenamePreset(entry);
                               else if (result == 3)
                                   safeThis->performDeletePreset(entry);
                           });
    }

    void performDeletePreset(const PresetEntry& entry)
    {
        juce::String msg;
        bool ok = false;
        if (adapter.deletePreset)
            ok = adapter.deletePreset(entry, msg);
        else if (entry.file.existsAsFile())
            ok = entry.file.moveToTrash();

        if (ok)
        {
            favourites.erase(entry.key);
            saveFavourites();
            refresh();
            status.setText(msg.isNotEmpty() ? msg : ("Deleted: " + entry.name), juce::dontSendNotification);
            if (adapter.onPresetChanged)
                adapter.onPresetChanged();
        }
        else
        {
            status.setText(msg.isNotEmpty() ? msg : "Could not delete preset.", juce::dontSendNotification);
        }
    }

    // In-overlay themed rename dialog (never hides behind always-on-top DAW windows)
    class InlineRenameOverlay final : public juce::Component,
                                      private juce::TextEditor::Listener
    {
    public:
        InlineRenameOverlay(const juce::String& initialName,
                            std::function<void(const juce::String&)> onConfirmIn,
                            std::function<void()> onCancelIn)
            : onConfirm(std::move(onConfirmIn)), onCancel(std::move(onCancelIn))
        {
            title.setText("RENAME USER PRESET", juce::dontSendNotification);
            title.setFont(theme::makeUiFont(11.5f, true));
            title.setColour(juce::Label::textColourId, theme::kGold);
            addAndMakeVisible(title);

            editor.setFont(theme::makeUiFont(13.0f));
            editor.setColour(juce::TextEditor::backgroundColourId, theme::kSurfaceWell);
            editor.setColour(juce::TextEditor::outlineColourId, theme::kCardBorder);
            editor.setColour(juce::TextEditor::focusedOutlineColourId, theme::kGold);
            editor.setColour(juce::TextEditor::textColourId, theme::kTextMain);
            editor.setText(initialName, false);
            editor.setSelectAllWhenFocused(true);
            editor.addListener(this);
            addAndMakeVisible(editor);

            okBtn.setButtonText("RENAME");
            okBtn.getProperties().set("solidOn", true);
            okBtn.setToggleState(true, juce::dontSendNotification);
            okBtn.onClick = [this] { confirm(); };
            addAndMakeVisible(okBtn);

            cancelBtn.setButtonText("CANCEL");
            cancelBtn.onClick = [this] { if (onCancel) onCancel(); };
            addAndMakeVisible(cancelBtn);
        }

        ~InlineRenameOverlay() override { editor.removeListener(this); }

        void focusEditor() { editor.grabKeyboardFocus(); }

        void paint(juce::Graphics& g) override
        {
            g.fillAll(juce::Colours::black.withAlpha(0.55f));
            const auto box = getBoxBounds().toFloat();
            g.setColour(theme::kCardBg);
            g.fillRoundedRectangle(box, 8.0f);
            g.setColour(theme::kGold.withAlpha(0.8f));
            g.drawRoundedRectangle(box.reduced(0.5f), 8.0f, 1.2f);
        }

        void resized() override
        {
            auto b = getBoxBounds().reduced(14);
            title.setBounds(b.removeFromTop(20));
            b.removeFromTop(8);
            editor.setBounds(b.removeFromTop(28));
            b.removeFromTop(12);
            auto btns = b.removeFromBottom(26);
            okBtn.setBounds(btns.removeFromRight(84));
            btns.removeFromRight(8);
            cancelBtn.setBounds(btns.removeFromRight(76));
        }

    private:
        juce::Rectangle<int> getBoxBounds() const
        {
            return getLocalBounds().withSizeKeepingCentre(std::min(360, std::max(220, getWidth() - 40)), 122);
        }

        void confirm()
        {
            if (onConfirm)
                onConfirm(editor.getText().trim());
        }

        void textEditorReturnKeyPressed(juce::TextEditor&) override { confirm(); }
        void textEditorEscapeKeyPressed(juce::TextEditor&) override { if (onCancel) onCancel(); }

        juce::Label title;
        juce::TextEditor editor;
        juce::TextButton okBtn, cancelBtn;
        std::function<void(const juce::String&)> onConfirm;
        std::function<void()> onCancel;
    };

    void promptRenamePreset(const PresetEntry& entry)
    {
        renameOverlay.reset();
        juce::Component::SafePointer<PresetBrowser> safeThis(this);
        renameOverlay = std::make_unique<InlineRenameOverlay>(
            entry.name,
            [safeThis, entry](const juce::String& newName)
            {
                if (safeThis == nullptr)
                    return;
                safeThis->renameOverlay.reset();
                if (newName.isEmpty() || newName == entry.name)
                    return;

                const bool wasFav = safeThis->isFavourite(entry.key);
                juce::String msg;
                bool ok = false;
                juce::File targetFile;
                if (safeThis->adapter.renamePreset)
                {
                    ok = safeThis->adapter.renamePreset(entry, newName, msg);
                }
                else if (entry.file.existsAsFile())
                {
                    const auto ext = entry.file.getFileExtension();
                    const auto sanitized = juce::File::createLegalFileName(newName);
                    targetFile = entry.file.getSiblingFile(sanitized + ext);
                    if (!targetFile.existsAsFile())
                        ok = entry.file.moveFileTo(targetFile);
                    else
                        msg = "A preset with that name already exists.";
                }
                if (ok)
                {
                    safeThis->refresh();
                    if (wasFav)
                    {
                        safeThis->favourites.erase(entry.key);
                        for (const auto& e : safeThis->allEntries)
                        {
                            if (e.isUser && (e.name == newName || (targetFile.existsAsFile() && e.file == targetFile)))
                            {
                                safeThis->favourites.insert(e.key);
                                break;
                            }
                        }
                        safeThis->saveFavourites();
                        safeThis->rebuild(true, true);
                    }
                    safeThis->status.setText(msg.isNotEmpty() ? msg : ("Renamed to: " + newName), juce::dontSendNotification);
                    if (safeThis->adapter.onPresetChanged)
                        safeThis->adapter.onPresetChanged();
                }
                else
                {
                    safeThis->status.setText(msg.isNotEmpty() ? msg : "Could not rename preset.", juce::dontSendNotification);
                }
            },
            [safeThis]()
            {
                if (safeThis != nullptr)
                    safeThis->renameOverlay.reset();
            });
        renameOverlay->setBounds(getLocalBounds());
        addAndMakeVisible(*renameOverlay);
        renameOverlay->toFront(true);
        renameOverlay->focusEditor();
    }

    void listBoxItemDoubleClicked(int row, const juce::MouseEvent& e) override
    {
        if (e.x < kStarWidth)
            return;
        if (juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
        {
            loadEntry(allEntries[static_cast<size_t>(visible[static_cast<size_t>(row)])]);
            close();
        }
    }

    void returnKeyPressed(int row) override
    {
        if (juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
        {
            loadEntry(allEntries[static_cast<size_t>(visible[static_cast<size_t>(row)])]);
            close();
        }
    }

    void selectedRowsChanged(int row) override
    {
        if (syncing)
            return;
        // Avoid loading preset when the user only clicked the favourite star column
        const auto pos = list.getMouseXYRelative();
        if (list.isMouseButtonDown() && pos.x >= 0 && pos.x < kStarWidth)
            return;
        if (juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
            loadEntry(allEntries[static_cast<size_t>(visible[static_cast<size_t>(row)])]);
    }

    // KeyListener on search box for Up/Down navigation
    bool keyPressed(const juce::KeyPress& key, juce::Component*) override
    {
        if (key == juce::KeyPress::downKey || key == juce::KeyPress::upKey)
        {
            if (visible.empty())
                return true;
            const int dir = (key == juce::KeyPress::downKey) ? 1 : -1;
            const int cur = list.getSelectedRow();
            const int next = (cur < 0)
                ? (dir > 0 ? 0 : static_cast<int>(visible.size()) - 1)
                : juce::jlimit(0, static_cast<int>(visible.size()) - 1, cur + dir);
            list.selectRow(next, false, true);
            list.scrollToEnsureRowIsOnscreen(next);
            return true;
        }
        return false;
    }

    // TextEditor::Listener
    void textEditorTextChanged(juce::TextEditor&) override { rebuild(false, false); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { close(); }
    void textEditorReturnKeyPressed(juce::TextEditor&) override
    {
        const int row = list.getSelectedRow();
        if (juce::isPositiveAndBelow(row, static_cast<int>(visible.size())))
            returnKeyPressed(row);
        else if (!visible.empty())
            returnKeyPressed(0);
    }

    Adapter adapter;
    std::vector<PresetEntry> allEntries;
    std::vector<int> visible;
    std::set<juce::String> favourites;
    juce::String category;
    int currentRow { -1 };
    bool syncing { false };

    juce::Label titleLabel;
    juce::TextEditor search;
    juce::TextButton closeButton;
    std::unique_ptr<CategoryList> categories;
    juce::ListBox list { "Presets" };
    juce::Label status;
    juce::TextButton initButton, saveButton, importButton, folderButton, refreshButton;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<InlineRenameOverlay> renameOverlay;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PresetBrowser)
};
} // namespace nbundle
