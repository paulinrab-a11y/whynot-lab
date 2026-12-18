// Autoteste das formas prontas na automação (07/12; docs/pesquisa-comunidade-2026-12.md, "LFO na automação"):
// - automation.shape: seno, triângulo, rampas, quadrada e aleatório com semente, no trecho e no ciclo pedidos,
//   entre min e max; fora do trecho a curva fica; desfazer volta a curva de antes num passo;
// - pedidos errados (forma, trecho, ciclo curto, pontos demais) recusados sem mexer na curva;
// - o submenu da raia (Desenhar uma forma) e o caminho da tela, com captura sem janela (formas-automacao.png).

#include "SelfTestKit.h"
#include "../../automation/AutomationTarget.h"
#include "../../automation/Shapes.h"
#include "../../ui/AutomationLanes.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    std::vector<automation::Point> pointsIn (const Project& p, const juce::String& laneId)
    {
        const auto* lane = p.findLane (laneId);
        return lane != nullptr ? automation::pointsOf (*lane) : std::vector<automation::Point>();
    }

    float at (const Project& p, const juce::String& laneId, double tick)   { return automation::positionAt (pointsIn (p, laneId), tick, -1.0f); }

    bool near (float a, float b, float tol = 0.02f)   { return std::abs (a - b) <= tol; }

    juce::String num (float v)   { return juce::String (v, 2); }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }
}

void runAutomationShapesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto P = [&model]() -> const Project& { return model.get(); };

    rep.section ("Formas prontas na automação (LFO, pesquisa da comunidade, 07/12)"_t);

    // 4 compassos na playlist: a música vai até 15360 ticks
    app.run ("project.new");
    app.run ("pattern.add");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 4 }, { "unit", "bars" } }));
    const int bar = ticksPerBar4, end = 4 * ticksPerBar4;

    const auto track = P().mixer.empty() ? juce::String() : P().mixer.front().id;
    const auto laneId = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", track }, { "param", "volume" } }) } }))
                            .value["lane"].toString();
    rep.check (laneId.isNotEmpty() && P().songEndTicks() == end, "uma curva de volume e 4 compassos na música"_t);

    if (laneId.isEmpty())
        return;

    // seno de 1 compasso na música toda (o padrão do trecho): embaixo no começo, em cima no meio de cada ciclo
    auto res = app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "sine" }, { "cycle", bar } }));
    rep.check (res.ok && (int) res.value["points"] == 4 * 16 + 1 && (int) res.value["to"] == end
                   && near (at (P(), laneId, 0), 0.0f) && near (at (P(), laneId, bar / 2), 1.0f) && near (at (P(), laneId, bar), 0.0f)
                   && near (at (P(), laneId, 2 * bar + bar / 4), 0.5f, 0.03f) && near (at (P(), laneId, end), 0.0f),
               "seno de 1 compasso na música toda: "_t + juce::String ((int) res.value["points"]) + " pontos; 0 / meio / 1/4 do ciclo = "
                   + num (at (P(), laneId, 0)) + " / " + num (at (P(), laneId, bar / 2)) + " / " + num (at (P(), laneId, 2 * bar + bar / 4))
                   + (res.ok ? juce::String() : ": " + res.error));

    // rampa que desce a cada tempo, entre 0,2 e 0,9 (o "bombear" do trap)
    res = app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "rampDown" }, { "cycle", 1 }, { "unit", "beats" }, { "min", 0.2 }, { "max", 0.9 } }));
    rep.check (res.ok && near (at (P(), laneId, 0), 0.9f) && near (at (P(), laneId, 959), 0.2f) && near (at (P(), laneId, 960), 0.9f)
                   && near (at (P(), laneId, 480), 0.55f),
               "rampa que desce a cada tempo, 0,9 para 0,2: "_t + num (at (P(), laneId, 0)) + " / " + num (at (P(), laneId, 480)) + " / "
                   + num (at (P(), laneId, 959)));

    // quadrada de 1/4 e triângulo
    app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "square" }, { "cycle", 960 } }));
    const bool square = near (at (P(), laneId, 100), 1.0f) && near (at (P(), laneId, 600), 0.0f) && near (at (P(), laneId, 1000), 1.0f);
    app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "triangle" }, { "cycle", 960 } }));
    const bool triangle = near (at (P(), laneId, 240), 0.5f) && near (at (P(), laneId, 480), 1.0f) && near (at (P(), laneId, 720), 0.5f);
    rep.check (square && triangle, "quadrada (liga metade do ciclo) e triângulo (sobe até o meio e desce)"_t);

    // rampa que sobe: começa embaixo e chega em cima no fim do ciclo
    app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "rampUp" }, { "cycle", 2 }, { "unit", "beats" } }));
    rep.check (near (at (P(), laneId, 0), 0.0f) && near (at (P(), laneId, 1919), 1.0f) && near (at (P(), laneId, 1920), 0.0f), "rampa que sobe a cada 2 tempos"_t);

    // aleatória: a mesma semente repete; cada ciclo segura um valor
    app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "random" }, { "cycle", 1 }, { "unit", "beats" }, { "seed", 42 } }));
    const auto first = pointsIn (P(), laneId);
    app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "random" }, { "cycle", 1 }, { "unit", "beats" }, { "seed", 42 } }));
    const auto again = pointsIn (P(), laneId);
    bool same = first.size() == again.size() && first.size() == 32 + 1, holds = true, varies = false;   // (29/12) + a emenda depois do trecho

    for (size_t i = 0; same && i < first.size(); ++i)
        same = first[i].t == again[i].t && near (first[i].v, again[i].v, 1.0e-6f);

    for (size_t i = 0; i + 1 < first.size(); i += 2)
    {
        holds = holds && near (first[i].v, first[i + 1].v, 1.0e-6f);
        varies = varies || (i >= 2 && ! near (first[i].v, first[i - 2].v, 0.01f));
    }

    rep.check (same && holds && varies, "aleatória com semente: repete igual, segura um valor por tempo e muda entre os tempos"_t);

    // só o trecho: o compasso 2 vira seno; o que estava antes e depois fica
    app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 0.3 } }),
                                                                                                    args ({ { "t", 3 * bar }, { "v", 0.7 } }) } } }));
    res = app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "sine" }, { "from", 1 }, { "to", 2 }, { "unit", "bars" }, { "cycle", 0.5 },
                                              { "min", 0.4 }, { "max", 0.6 } }));
    const auto mixed = pointsIn (P(), laneId);
    rep.check (res.ok && mixed.size() == 2 + 2 * 16 + 1 + 2 &&   /* (29/12) + as 2 emendas */ mixed.front().t == 0 && near (mixed.front().v, 0.3f) && mixed.back().t == 3 * bar
                   && near (mixed.back().v, 0.7f) && near (at (P(), laneId, bar + bar / 4), 0.6f) && near (at (P(), laneId, bar), 0.4f),
               "só o compasso 2 vira seno entre 0,4 e 0,6; os pontos de fora ficam ("_t + juce::String ((int) mixed.size()) + " pontos)");

    app.run ("edit.undo");
    rep.check (pointsIn (P(), laneId).size() == 2, "desfazer volta a curva de antes num passo"_t);

    // pedidos errados: nada muda
    const auto before = pointsIn (P(), laneId).size();
    const bool refused = ! app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "wobble" } })).ok
                      && ! app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "sine" }, { "from", 2 }, { "to", 1 }, { "unit", "bars" } })).ok
                      && ! app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "sine" }, { "cycle", 10 } })).ok
                      && ! app.run ("automation.shape", args ({ { "lane", laneId }, { "shape", "sine" }, { "to", 5000 }, { "unit", "bars" }, { "cycle", 0.03125 } })).ok
                      && ! app.run ("automation.shape", args ({ { "lane", "au_nao" }, { "shape", "sine" } })).ok;
    rep.check (refused && pointsIn (P(), laneId).size() == before, "forma, trecho, ciclo curto, pontos demais e curva errada: recusados sem mexer"_t);

    // a função pura: nada passa do fim do trecho, e o tempo sempre anda
    {
        const auto pts = automation::shapePoints ("square", 100, 1000, 300, 0.1f, 0.8f);
        bool ok = ! pts.empty() && pts.front().t == 100;

        for (size_t i = 0; i < pts.size(); ++i)
            ok = ok && pts[i].t <= 1000 && (i == 0 || pts[i].t > pts[i - 1].t) && pts[i].v >= 0.1f && pts[i].v <= 0.8f;

        rep.check (ok && automation::shapePoints ("nada", 0, 100, 10, 0, 1).empty(), "a função das formas fica no trecho, em ordem e entre min e max"_t);
    }

    // a tela: o submenu e o caminho do menu, com captura
    {
        app.run ("automation.setPoints", args ({ { "lane", laneId }, { "points", juce::Array<juce::var>() } }));

        theme::LookAndFeel laf;
        juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
        parent.setLookAndFeel (&laf);
        AutomationLanes lanes (app);
        parent.setSize (1100, 400);
        parent.addAndMakeVisible (lanes);
        lanes.refresh (P());
        lanes.setView (0.0, 1000.0f / (float) end);
        lanes.setBounds (0, 0, 1100, lanes.getIdealHeight());

        juce::String status;
        lanes.onStatus = [&status] (const juce::String& s, bool) { status = s; };
        rep.check (lanes.makeShapeMenu (laneId).getNumItems() == 6, "botão direito no nome da curva: 6 formas, cada uma com 5 ciclos"_t);
        const bool applied = lanes.applyShape (laneId, "rampDown", ticksPerBeat);   // antes da mensagem: ela mostra o aviso
        rep.check (applied && pointsIn (P(), laneId).size() == 32 && status.contains ("pontos"),
                   "pela tela: rampa que desce a cada tempo na música toda ("_t + status + ")");

        lanes.refresh (P());
        rep.check (savePng (lanes, ctx.work.getChildFile ("formas-automacao.png")), "captura da raia com a forma (formas-automacao.png)"_t);
        parent.removeChildComponent (&lanes);
        parent.setLookAndFeel (nullptr);
    }
}

} // namespace whynot::selftest
