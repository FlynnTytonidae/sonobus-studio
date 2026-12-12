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
                                  "Midnight OLED", "Silver Hardware", "Classic 2000", "Virtual Console", "Tracker 95", "Phosphor Terminal", "Tape Machine", "Rack DSP", "Glass DAW 2008"};
    return names[juce::jlimit(0,11,i)];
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
            s.theme = juce::jlimit(0,11,lines[0].getIntValue());
            s.accent = juce::jlimit(0,7,lines[1].getIntValue());
            s.font = juce::jlimit(85,110,lines[2].getIntValue());
            if (validHex(lines[3])) s.custom = lines[3].toUpperCase();
        }
    }
#endif
    return s;
}
// Accessed only on the GUI thread; replace after the old editor is destroyed.
inline Settings& currentSettings() {
    static Settings settings = load();
    return settings;
}
inline const Settings& active() { return currentSettings(); }
inline void reload() { currentSettings() = load(); }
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
        case 5: return {Colour(0xff272a2e),Colour(0xff42474d),Colour(0xff8c9299),Colour(0xff79b4e5),Colour(0xffb5c1c9)};
        case 6: return {Colour(0xff17242b),Colour(0xff30434d),Colour(0xff6a8692),Colour(0xff50cbd8),Colour(0xffe0ac59)};
        case 7: return {Colour(0xff20223a),Colour(0xff383c58),Colour(0xff777b9e),Colour(0xff67bde8),Colour(0xffe3c77d)};
        case 8: return {Colour(0xff07120b),Colour(0xff10251a),Colour(0xff42664a),Colour(0xff85ef79),Colour(0xffb6ed91)};
        case 9: return {Colour(0xff322a22),Colour(0xff594b3a),Colour(0xff9a876a),Colour(0xffe4bf77),Colour(0xffe8d6b4)};
        case 10:return {Colour(0xff161922),Colour(0xff333746),Colour(0xff747d91),Colour(0xff72b7ff),Colour(0xffd19be3)};
        case 11:return {Colour(0xff17232b),Colour(0xff364a56),Colour(0xff738e9d),Colour(0xff66e0e7),Colour(0xffa3d8f4)};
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
inline bool hardware(int theme) { return theme==2 || theme==4 || theme>=5; }
inline bool hardware() {
#if JUCE_ANDROID
    return hardware(active().theme);
#else
    return false;
#endif
}
inline float corner(int theme) { return theme==5 || theme==7 || theme==8 ? 0.0f : theme==6 || theme==10 ? 2.0f : theme==11 ? 9.0f : 4.0f; }

inline void surface(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour base,
                    int theme, bool down=false, bool strong=true) {
    if (r.isEmpty() || base.isTransparent()) return;
    using namespace juce;
    if (!hardware(theme)) { g.setColour(base); g.fillRoundedRectangle(r,4.0f); return; }
    if(theme==7 || theme==8) {
        g.setColour(down ? base.darker(0.22f) : base);
        g.fillRect(r);
        g.setColour(base.brighter(theme==7?0.65f:0.35f));
        g.drawRect(r,1.0f);
        if(theme==7 && r.getWidth()>5 && r.getHeight()>5) {
            g.setColour(down?Colours::black:base.brighter(0.8f));
            g.drawLine(r.getX()+1,r.getY()+1,r.getRight()-1,r.getY()+1);
            g.drawLine(r.getX()+1,r.getY()+1,r.getX()+1,r.getBottom()-1);
            g.setColour(base.darker(0.65f));
            g.drawLine(r.getX()+1,r.getBottom()-1,r.getRight()-1,r.getBottom()-1);
        } else if(theme==8 && down) {
            g.setColour(palette(theme).primary.withAlpha(0.7f));
            g.drawRect(r.reduced(2.0f),1.0f);
        }
        return;
    }
    const float k=strong?(theme==11?0.55f:0.26f):0.10f;
    auto light=base.brighter(k), dark=base.darker(strong?0.42f:0.16f);
    if (down) std::swap(light,dark);
    ColourGradient grad(light,r.getX(),r.getY(),dark,r.getX(),r.getBottom(),false);
    if(theme==9) {
        grad.addColour(0.22,base.brighter(0.18f));
        grad.addColour(0.82,base.darker(0.15f));
    } else if(theme==10) {
        grad.addColour(0.10,base.brighter(0.35f));
        grad.addColour(0.16,base);
        grad.addColour(0.85,base.darker(0.38f));
    } else if(theme==11) {
        grad.addColour(0.46,base.brighter(0.22f));
        grad.addColour(0.51,base.darker(0.52f));
        grad.addColour(0.94,base.brighter(0.12f));
    } else if(theme==6 || theme==4) {
        grad.addColour(0.46,base.brighter(down?0.0f:0.10f));
        grad.addColour(0.50,base.darker(down?0.0f:0.13f));
    }
    g.setGradientFill(grad);
    float cr=corner(theme);
    g.fillRoundedRectangle(r,cr);
    g.setColour(Colours::black.withAlpha(base.getFloatAlpha()*0.70f));
    g.drawRoundedRectangle(r.reduced(0.5f),cr,1.0f);
    if(strong && r.getWidth()>4 && r.getHeight()>4) {
        auto e=r.reduced(1.5f);
        g.setColour((down?Colours::black:Colours::white).withAlpha(base.getFloatAlpha()*0.25f));
        g.drawLine(e.getX()+cr,e.getY(),e.getRight()-cr,e.getY(),1.0f);
        g.drawLine(e.getX(),e.getY()+cr,e.getX(),e.getBottom()-cr,1.0f);
        g.setColour((down?Colours::white:Colours::black).withAlpha(base.getFloatAlpha()*0.40f));
        g.drawLine(e.getX()+cr,e.getBottom(),e.getRight()-cr,e.getBottom(),1.0f);
        g.drawLine(e.getRight(),e.getY()+cr,e.getRight(),e.getBottom()-cr,1.0f);
    }
}
inline void surfaceFill(juce::Graphics& g, juce::Colour base, juce::Rectangle<float> bounds) {
    if (!hardware() || bounds.isEmpty()) {g.setColour(base);return;}
    if(active().theme==7 || active().theme==8) {g.setColour(base);return;}
    juce::ColourGradient grad(base.brighter(0.10f),bounds.getX(),bounds.getY(),
        base.darker(0.18f),bounds.getX(),bounds.getBottom(),false);
    g.setGradientFill(grad);
}
inline float androidFontScale() {
    return 0.90f * active().font / 100.0f;
}
}

#if JUCE_ANDROID
namespace juce { bool studioRequestAppearanceReload(); }
#endif
