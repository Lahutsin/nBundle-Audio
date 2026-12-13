#pragma once

#include <juce_graphics/juce_graphics.h>

// Colours shared by the editor and its overlay pages — unified nBundle Audio Obsidian & Champagne Gold palette.
namespace nSynth::ui
{
inline const juce::Colour kBackground   { 0xff0d0f13 };   // deep obsidian chassis
inline const juce::Colour kSurfaceWell  { 0xff0a0c10 };   // recessed OLED / plot / input well
inline const juce::Colour kPanel        { 0xff141820 };   // primary module surface
inline const juce::Colour kPanelTop     { 0xff1a1f2a };   // subtle top sheen for module gradient
inline const juce::Colour kPanelRaised  { 0xff191e28 };   // raised controls / buttons / caps
inline const juce::Colour kOutline      { 0xff242a36 };   // structural hairline border
inline const juce::Colour kOutlineLight { 0xff363e4f };   // specular / hover border highlight
inline const juce::Colour kText         { 0xffe8ecf2 };   // crisp off-white primary text
inline const juce::Colour kTextDim      { 0xff8b94a5 };   // cool-slate secondary labels
inline const juce::Colour kUpperAccent  { 0xffeab354 };   // signature champagne gold (UPPER layer)
inline const juce::Colour kLowerAccent  { 0xff4ea8e8 };   // sapphire sky-blue (LOWER layer)
inline const juce::Colour kPerfAccent   { 0xff42c288 };   // studio emerald (Performance / Wave Bank)
inline const juce::Colour kFavourite    { 0xffeab354 };   // champagne gold
inline const juce::Colour kNegative     { 0xffe05252 };   // crisp coral-red
inline const juce::Colour kModAccent    { 0xffc78cff };   // luminous orchid-violet (modulation)
} // namespace nSynth::ui
