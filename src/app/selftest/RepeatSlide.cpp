// Autoteste (29/12, leva 29): note repeat numa nota com slide, num canal mono. Todo golpe herdava o slide: o canal
// mono encostava um golpe no outro e o MIDI juntava tudo num glide só; o rolo sumia.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"

namespace whynot::selftest
{

void runRepeatSlideSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Note repeat numa nota com slide (29/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    app.run ("channel.setMono", args ({ { "channel", ch }, { "on", true } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
        args ({ { "t", 0 }, { "len", 480 }, { "key", 48 } }),
        args ({ { "t", 480 }, { "len", 960 }, { "key", 55 }, { "slide", true }, { "repeat", 240 } }) } } }));

    const auto& p = model.get();
    const auto* pat = p.currentPatternPtr();
    const auto* c = p.findChannel (ch);
    const auto played = pat != nullptr && c != nullptr ? Projector::notesFor (p, *pat, *c, pat->lengthTicks()) : std::vector<Note>();
    int hits = 0, sliding = 0;

    for (auto& n : played)
        if (n.key == 55)
        {
            ++hits;
            sliding += n.slide ? 1 : 0;
        }

    rep.check (hits == 4 && sliding == 1,
               "os 4 golpes tocam e só o primeiro desliza: "_t + juce::String (hits) + " golpes, " + juce::String (sliding) + " com slide");

    app.run ("project.new");
}

} // namespace whynot::selftest
