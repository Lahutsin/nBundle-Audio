#pragma once

#include <juce_graphics/juce_graphics.h>

// Colours shared by the editor and its overlay pages.
namespace nSynth::ui
{
inline const juce::Colour kBackground   { 0xff101218 };   // deep obsidian chassis
inline const juce::Colour kSurfaceWell  { 0xff0b0d12 };   // recessed OLED / plot / input well
inline const juce::Colour kPanel        { 0xff191c24 };   // primary module surface
inline const juce::Colour kPanelTop     { 0xff202430 };   // subtle top sheen for module gradient
inline const juce::Colour kPanelRaised  { 0xff262b38 };   // raised controls / buttons / caps
inline const juce::Colour kOutline      { 0xff2c3140 };   // structural hairline border
inline const juce::Colour kOutlineLight { 0xff3f475c };   // specular / hover border highlight
inline const juce::Colour kText         { 0xffedf0f6 };   // crisp off-white primary text
inline const juce::Colour kTextDim      { 0xff8b93a7 };   // cool-slate secondary labels
inline const juce::Colour kUpperAccent  { 0xff38b6ff };   // luminous cyan-blue (UPPER layer)
inline const juce::Colour kLowerAccent  { 0xffff8c42 };   // warm amber-orange (LOWER layer)
inline const juce::Colour kPerfAccent   { 0xff7ce089 };   // studio emerald-mint (Performance / Wave Bank)
inline const juce::Colour kFavourite    { 0xffffcc4d };   // warm gold
inline const juce::Colour kNegative     { 0xffff5c6c };   // crisp coral-red
inline const juce::Colour kModAccent    { 0xffc78cff };   // luminous orchid-violet (modulation)
} // namespace nSynth::ui
