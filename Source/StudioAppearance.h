// SPDX-License-Identifier: GPLv3-or-later WITH Appstore-exception
#pragma once
#include "JuceHeader.h"

// Presentation only. No state here is used by the audio or network engine.
namespace StudioAppearance {
struct Settings {
    int theme = 0;
    int accent = 0;
    int font = 100;
    juce::String custom = "4CA9E1";
};

inline const char* themeName(int i) {
    static const char* names[] = {"Original SonoBus", "Studio Graphite", "Analog Console",
                                  "Midnight OLED", "Silver Hardware"};
    return names[juce::jlimit(0,4,i)];
}
inline juce::File settingsFile() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("sonobus-studio-appearance-v1.txt");
}
inline bool validHex(const juce::String& value) {
    return value.length() == 6 && value.containsOnly("0123456789abcdefABCDEF");
}
inline Settings load() {
    Settings s;
#if JUCE_ANDROID
    auto f = settingsFile();
    if (f.existsAsFile()) {
        auto lines = juce::StringArray::fromLines(f.loadFileAsString());
        if (lines.size() >= 4) {
            s.theme = juce::jlimit(0,4,lines[0].getIntValue());
            s.accent = juce::jlimit(0,7,lines[1].getIntValue());
            s.font = juce::jlimit(85,110,lines[2].getIntValue());
            if (validHex(lines[3])) s.custom = lines[3].toUpperCase();
        }
    }
#endif
    return s;
}
inline const Settings& active() {
    static const Settings settings = load();
    return settings;
}
inline bool save(const Settings& s) {
    return settingsFile().replaceWithText(juce::String(s.theme)+"\n"+juce::String(s.accent)+"\n"
        +juce::String(s.font)+"\n"+s.custom+"\n");
}
struct Palette {
    juce::Colour base, panel, edge, primary, secondary;
};
inline Palette palette(int theme) {
    using juce::Colour;
    switch (theme) {
        case 1: return {Colour(0xff151b22),Colour(0xff29333e),Colour(0xff637181),Colour(0xff4cb5db),Colour(0xff87a6c4)};
        case 2: return {Colour(0xff201b17),Colour(0xff3a3027),Colour(0xff776351),Colour(0xffd7a054),Colour(0xffb98a67)};
        case 3: return {Colour(0xff000000),Colour(0xff101216),Colour(0xff454b54),Colour(0xff53d9ce),Colour(0xffa5c9e7)};
        case 4: return {Colour(0xff22272c),Colour(0xff404950),Colour(0xff929da5),Colour(0xff72c7ed),Colour(0xffc2cbd2)};
        default:return {Colour(0xff000000),Colour(0xff262626),Colour(0xff777777),Colour(0xff47b0f8),Colour(0xff9276aa)};
    }
}
inline juce::Colour accent(const Settings& s) {
    using juce::Colour;
    switch(s.accent) {
        case 1: return Colour(0xff4ca9e1);
        case 2: return Colour(0xff40c8b3);
        case 3: return Colour(0xffd6a253);
        case 4: return Colour(0xffb38cec);
        case 5: return Colour(0xff77bc83);
        case 6: return Colour(0xffc6cbd0);
        case 7: return Colour(0xff000000u | (juce::uint32)s.custom.getHexValue32());
        default: return palette(s.theme).primary;
    }
}
inline juce::Colour colourFor(juce::Colour c, const Settings& s) {
    if (c.isTransparent() || (s.theme==0 && s.accent==0)) return c;
    const float r=c.getFloatRed(), g=c.getFloatGreen(), b=c.getFloatBlue();
    const float hi=juce::jmax(r,g,b), lo=juce::jmin(r,g,b);
    auto p=palette(s.theme);
    // Dark surfaces and separators only; white/grey text and status colors
    // stay readable. Preserve alpha, including transparent button backgrounds.
    if ((hi-lo<0.025f && hi<=0.56f) || (hi<0.14f && r>g && b>g)) {
        if(s.theme==0) return c;
        auto dest=hi<=0.15f ? p.base.interpolatedWith(p.panel,hi/0.15f)
                            : p.panel.interpolatedWith(p.edge,juce::jlimit(0.0f,1.0f,(hi-0.15f)/0.41f));
        return dest.withAlpha(c.getFloatAlpha());
    }
    // The original blue selection / purple fader families. Preserve relative
    // brightness so a selected button and a bright label remain distinct.
    const bool blue=b>r+0.10f && b>g+0.025f;
    const bool purple=r>g+0.035f && b>g+0.035f && hi-lo<0.55f;
    if (!blue && !purple) return c;
    auto dest=s.accent==0 ? (purple?p.secondary:p.primary) : accent(s);
    // Prevent black custom accents from making active controls disappear.
    if(dest.getBrightness()<0.32f) dest=dest.withBrightness(0.32f);
    return dest.withBrightness(juce::jlimit(0.0f,1.0f,hi*(purple?1.08f:1.0f)))
               .withAlpha(c.getFloatAlpha());
}
inline juce::Colour colour(juce::Colour c) {
#if JUCE_ANDROID
    return colourFor(c,active());
#else
    return c;
#endif
}
inline float androidFontScale() {
    return 0.90f * active().font / 100.0f;
}
}
