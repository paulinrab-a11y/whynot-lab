// Autoteste dos clips de automação (22/12): um trecho da curva que se repete na linha do tempo, ligado.
// - automation.repeat: o compasso 1 repete 3 vezes; as cópias soam como a origem;
// - mexer na origem (setPoints) muda as cópias; o desenho dentro de uma cópia volta para o da origem;
// - salvar e abrir mantém o clip; desfazer volta a curva sem clip num passo;
// - automation.unlinkClips solta: as cópias ficam como pontos, e a origem passa a mudar sozinha;
// - pedidos errados (trecho curto, cópia em cima da origem, além do fim) recusados;
// - a tela: o submenu da raia e o caminho do clique, com captura sem janela (clips-automacao.png).

#include "SelfTestKit.h"
#include "../../automation/AutomationTarget.h"
#include "../../ui/AutomationLanes.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    std::vector<automation::Point> lanePoints (const Project& p, const juce::String& laneId)
    {
        const auto* lane = p.findLane (laneId);
        return lane != nullptr ? automation::pointsOf (*lane) : std::vector<automation::Point>();
    }

    /** A maior diferença entre a cópia k (compasso k) e a origem (compasso 0), tick a tick. */
    float copyError (const Project& p, const juce::String& laneId, int k)
    {
        const auto pts = lanePoints (p, laneId);
        float worst = pts.empty() ? 1.0f : 0.0f;

        for (int t = 0; t < ticksPerBar4; t += 3)
            worst = juce::jmax (worst, std::abs (automation::positionAt (pts, k * ticksPerBar4 + t, 0.0f) - automation::positionAt (pts, t, 0.0f)));

        return worst;
    }

    juce::var ramp (float a, float b, float c)
    {
        juce::Array<juce::var> pts;
        pts.add (args ({ { "t", 0 }, { "v", a } }));
        pts.add (args ({ { "t", ticksPerBar4 / 2 }, { "v", b } }));
        pts.add (args ({ { "t", ticksPerBar4 - 1 }, { "v", c } }));
        return pts;
    }
}

void runAutomationClipsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto P = [&model]() -> const Project& { return model.get(); };
    const int bar = ticksPerBar4;

    rep.section ("Clips de automação: um compasso que se repete, ligado (22/12)"_t);

    app.run ("project.new");
    app.run ("pattern.add");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 8 }, { "unit", "bars" } }));
    const auto track = P().mixer.empty() ? juce::String() : P().mixer.front().id;
    const auto laneId = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", track }, { "param", "volume" } }) } }))
                            .value["lane"].toString();

    const bool ready = laneId.isNotEmpty() && app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", ramp (0.2f, 0.9f, 0.4f) } })).ok;
    rep.check (ready, "uma curva de volume com uma subida e uma descida no compasso 1"_t);

    if (! ready)
        return;

    auto r = app.run ("automation.repeat", args ({ { "lane", laneId }, { "from", 0 }, { "to", 1 }, { "times", 3 }, { "unit", "bars" } }));
    const float e1 = copyError (P(), laneId, 1), e3 = copyError (P(), laneId, 3);
    rep.check (r.ok && P().findLane (laneId)->clips.size() == 1 && e1 < 0.001f && e3 < 0.001f
                   && std::abs (automation::positionAt (lanePoints (P(), laneId), 4 * bar + 10, 0.0f) - 0.4f) < 0.01f,
               "repetir o compasso 1 três vezes: as cópias soam como ele (erro "_t + juce::String (juce::jmax (e1, e3), 4)
                   + "), e depois delas a curva segura o último valor");

    // ligado: mexer na origem muda as cópias
    app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", ramp (0.1f, 0.5f, 0.8f) } }));
    rep.check (copyError (P(), laneId, 2) < 0.001f && std::abs (automation::positionAt (lanePoints (P(), laneId), 2 * bar + bar / 2, 0.0f) - 0.5f) < 0.001f,
               "mexer na origem muda as cópias (o meio do compasso 3 foi para 0,50)"_t);

    // desenhar dentro de uma cópia: o normalise devolve a forma da origem
    {
        auto pts = lanePoints (P(), laneId);
        juce::Array<juce::var> list;

        for (auto& pt : pts)
            list.add (args ({ { "t", pt.t }, { "v", pt.t == 2 * bar + bar / 2 ? 0.95f : pt.v } }));

        app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", list } }));
        rep.check (copyError (P(), laneId, 2) < 0.001f, "o que se desenha dentro de uma cópia volta para a forma da origem"_t);
    }

    // salvar e abrir
    {
        const auto file = ctx.work.getChildFile ("clips_automacao.wnl");
        app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
        const auto before = *P().findLane (laneId);
        app.run ("project.new");
        app.run ("project.open", args ({ { "path", file.getFullPathName() } }));
        const auto* after = P().findLane (laneId);
        rep.check (after != nullptr && after->clips == before.clips && after->points == before.points
                       && file.loadFileAsString().contains ("\"clips\""),
                   "salvar e abrir: o clip e os pontos voltam iguais"_t);
    }

    // erros
    {
        const auto before = *P().findLane (laneId);
        const bool tooShort = ! app.run ("automation.repeat", args ({ { "lane", laneId }, { "from", 0 }, { "to", 10 } })).ok;
        const bool onSource = ! app.run ("automation.repeat", args ({ { "lane", laneId }, { "from", 0 }, { "to", bar }, { "at", bar / 2 } })).ok;
        const bool pastEnd = ! app.run ("automation.repeat", args ({ { "lane", laneId }, { "from", 0 }, { "to", bar }, { "times", 256 },
                                                                    { "at", maxTimelineTicks - bar } })).ok;
        rep.check (tooShort && onSource && pastEnd && *P().findLane (laneId) == before,
                   "recusados sem mexer na curva: trecho curto, cópia em cima da origem, cópias além do fim"_t);
    }

    // soltar: os pontos ficam; mexer na origem não muda mais as cópias
    {
        const auto pointsBefore = P().findLane (laneId)->points;
        r = app.run ("automation.unlinkClips", args ({ { "lane", laneId } }));
        const bool kept = P().findLane (laneId)->clips.empty() && P().findLane (laneId)->points == pointsBefore;
        juce::Array<juce::var> list;   // o meio da origem vai para 0,3; o resto (as cópias) fica

        for (auto& pt : lanePoints (P(), laneId))
            list.add (args ({ { "t", pt.t }, { "v", pt.t == bar / 2 ? 0.3f : pt.v } }));

        app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", list } }));
        const auto pts = lanePoints (P(), laneId);
        rep.check (r.ok && kept && std::abs (automation::positionAt (pts, bar / 2, 0.0f) - 0.3f) < 0.001f
                       && std::abs (automation::positionAt (pts, 2 * bar + bar / 2, 0.0f) - 0.5f) < 0.001f,
                   "soltar os clips deixa os pontos; depois, mexer na origem (0,3) não muda a cópia (0,5)"_t);
        app.run ("edit.undo");
        app.run ("edit.undo");
        rep.check (P().findLane (laneId)->clips.size() == 1, "desfazer volta o clip"_t);
    }

    // a tela: o submenu e o caminho do clique, com captura
    {
        app.run ("automation.repeat", args ({ { "lane", laneId }, { "from", 0 }, { "to", bar }, { "times", 0 } }));
        const bool cleared = P().findLane (laneId)->clips.empty();

        theme::LookAndFeel laf;
        juce::Component parent;   // fora da área de trabalho
        parent.setLookAndFeel (&laf);
        AutomationLanes lanes (app);
        parent.setSize (1100, 400);
        parent.addAndMakeVisible (lanes);
        lanes.refresh (P());
        lanes.setView (0.0, 1000.0f / (float) (8 * bar));
        lanes.setBounds (0, 0, 1100, lanes.getIdealHeight());

        juce::String status;
        lanes.onStatus = [&status] (const juce::String& s, bool) { status = s; };
        const bool done = lanes.repeatBar (laneId, 0, 7);
        rep.check (cleared && lanes.makeRepeatMenu (laneId, 0).getNumItems() == 4 && done && P().findLane (laneId)->clips.size() == 1
                       && P().findLane (laneId)->clips.front().copies.size() == 7 && status.contains ("ligado"),
                   "pela tela: times 0 solta; o submenu tem ×1, ×3, ×7 e ×15, e ×7 enche os 8 compassos ("_t + status + ")");

        lanes.refresh (P());
        juce::Image image (juce::Image::ARGB, 1100, juce::jmax (1, lanes.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (lanes.createComponentSnapshot (lanes.getLocalBounds(), true, 1.0f), 0, 0);
        }
        const auto png = ctx.work.getChildFile ("clips-automacao.png");
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura da raia com o clip e as 7 cópias (clips-automacao.png)"_t);
        parent.removeChildComponent (&lanes);
        parent.setLookAndFeel (nullptr);
    }
}

} // namespace whynot::selftest
