// Comandos da automação (entrega 3.5): uma curva por parâmetro, em ticks da música.
// Contrato do núcleo: automation.addLane { target }, automation.setPoints { lane, points } e
// automation.removeLane { lane }, cada um com desfazer. automation.list e automation.targets só leem.
// (26/10) automation.recordPass { passes } (uma passada gravada: um passo de desfazer), automation.setTension
// { lane, t, tension } e automation.setRecording { on } (o modo de gravar mexendo nos controles, fora do projeto).
// (07/12) automation.shape { lane, shape, from?, to?, cycle?, min?, max?, seed? }: forma pronta (LFO) num trecho, com desfazer.

#include "CommandRegistry.h"
#include "../automation/AutomationTarget.h"
#include "../automation/Shapes.h"

namespace whynot
{

namespace
{
    using params::schema;

    constexpr double maxTicks = (double) maxTimelineTicks;   // o teto da linha do tempo (10.000 compassos)

    int toTicks (const juce::var& args, double value)
    {
        const auto unit = params::string (args, "unit", "ticks");
        const double scale = unit == "steps" ? ticksPerStep : unit == "beats" ? ticksPerBeat : unit == "bars" ? ticksPerBar4 : 1.0;
        const double ticks = value * scale;
        return std::isfinite (ticks) ? juce::roundToInt (juce::jlimit (0.0, maxTicks, ticks)) : 0;
    }

    double field (const juce::var& o, const char* key, double fallback)
    {
        if (! o.isObject() || ! o.hasProperty (key))
            return fallback;

        const auto& v = o[key];
        const double d = (v.isDouble() || v.isInt() || v.isInt64()) ? (double) v : v.toString().getDoubleValue();
        return std::isfinite (d) ? d : fallback;
    }

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();

        for (auto& [k, v] : kv)
            o->setProperty (k, v);

        return juce::var (o);
    }

    AutomationTarget targetFrom (const juce::var& o)
    {
        AutomationTarget t;
        t.kind = o["kind"].toString();
        t.track = o["track"].toString();
        t.channel = o["channel"].toString();
        t.insert = o["insert"].toString();
        t.param = o["param"].toString();
        return automation::tidy (t);
    }

    juce::var targetVar (const AutomationTarget& t)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("kind", t.kind);

        if (t.track.isNotEmpty())    o->setProperty ("track", t.track);
        if (t.channel.isNotEmpty())  o->setProperty ("channel", t.channel);
        if (t.insert.isNotEmpty())   o->setProperty ("insert", t.insert);

        o->setProperty ("param", t.param);
        return juce::var (o);
    }

    /** O plugin VST3 vivo de um alvo (para os nomes e o número de parâmetros), ou nullptr. */
    juce::AudioPluginInstance* pluginFor (AppServices& app, const AutomationTarget& t)
    {
        if (t.kind == "insert")   return app.insertPluginInstance (t.track, t.insert);
        if (t.kind == "channel")  return app.channelPlugin (t.channel);
        return nullptr;
    }

    /** Nome para a tela: "Voz · Volume", "Voz · Filtro · Frequência", "Lead · Cutoff". */
    juce::String describe (const Project& p, AppServices& app, const AutomationTarget& t)
    {
        juce::StringArray parts;

        if (t.kind == "tempo")
            return "Andamento"_t;

        if (t.kind == "channel")
        {
            if (auto* c = p.findChannel (t.channel))
                parts.add (c->name);
        }
        else if (auto* m = p.findMixer (t.track))
        {
            parts.add (m->name);

            if (t.kind == "mixer")
                parts.add (t.param == "volume" ? juce::String ("Volume") : juce::String ("Pan"));

            if (auto* ins = t.kind == "insert" ? m->findInsert (t.insert) : nullptr)
            {
                if (auto* info = dsp::findEffect (ins->type.toStdString()); info != nullptr && ins->kind == "whynot")
                {
                    parts.add (juce::String::fromUTF8 (info->name));

                    if (const int index = info->indexOf (t.param.toRawUTF8()); index >= 0)
                        parts.add (juce::String::fromUTF8 (info->params[(size_t) index].name));
                }
                else
                {
                    parts.add (ins->type);
                }
            }
        }

        if (auto* plugin = pluginFor (app, t))
        {
            const auto& list = plugin->getParameters();
            const int index = t.param.getIntValue();

            if (juce::isPositiveAndBelow (index, list.size()))
                parts.add (list[index]->getName (64));
        }

        return parts.joinIntoString (" · "_t);
    }

    /** A tensão de um ponto do JSON ("tension"), de -1 a 1; ausente, 0. */
    float tensionOf (const juce::var& pt)
    {
        return (float) juce::jlimit (-1.0, 1.0, field (pt, "tension", 0.0));
    }

    /** Muda o valor do knob (fora da curva) de um alvo nativo, na unidade dele: o volume em dB, o pan, o parâmetro do
        efeito. VST3: false (o valor mora no plugin). */
    bool setBase (Project& p, const AutomationTarget& t, float value)
    {
        const auto range = automation::rangeFor (p, t);

        if (! range.has_value() || ! std::isfinite (value))
            return false;

        if (t.kind == "tempo")
        {
            p.bpm = range->clamp (value);   // fora da curva (e no PAT), o andamento é o BPM do projeto
            return true;
        }

        if (auto* m = p.findMixer (t.track))
        {
            if (t.kind == "mixer")
            {
                (t.param == "pan" ? m->pan : m->volumeDb) = range->clamp (value);
                return true;
            }

            if (auto* ins = t.kind == "insert" ? m->findInsert (t.insert) : nullptr; ins != nullptr && ins->kind != "vst3")
            {
                ins->params[t.param] = range->clamp (value);
                return true;
            }
        }

        return false;
    }

    juce::var targetInfo (const Project& p, AppServices& app, const AutomationTarget& t, const automation::Range& r,
                          float current, const juce::String& unit)
    {
        const char* scale = r.scale == automation::Range::Scale::log ? "log" : r.scale == automation::Range::Scale::fader ? "fader" : "linear";
        const auto* lane = p.laneFor (t);
        return object ({ { "target", targetVar (t) }, { "name", describe (p, app, t) }, { "min", r.min }, { "max", r.max },
                         { "value", current }, { "v", r.toNormalised (current) }, { "unit", unit }, { "scale", juce::String (scale) },
                         { "stepped", r.stepped }, { "lane", lane != nullptr ? juce::var (lane->id) : juce::var() } });
    }
}

void registerAutomationCommands (CommandRegistry& r)
{
    r.add ({ "automation.addLane", "Nova automação"_t,
             schema ({ { "target", "object", true, "O que a curva move: { kind: mixer | insert | channel | tempo, track | channel, insert?, param } (ver automation.targets; o andamento é { kind: tempo, param: bpm })"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 const auto t = targetFrom (a["target"]);

                 if (! automation::rangeFor (p, t).has_value())
                     return CommandResult::fail ("Alvo de automação não encontrado (veja automation.targets)."_t);

                 if (auto* plugin = pluginFor (c.app, t); plugin != nullptr && t.param.getIntValue() >= plugin->getParameters().size())
                     return CommandResult::fail ("Esse plugin não tem o parâmetro "_t + t.param + ".");

                 // uma curva por parâmetro: se já existe, devolve a mesma
                 if (auto* existing = p.laneFor (t))
                     return CommandResult::success (object ({ { "lane", existing->id }, { "existed", true } }));

                 AutomationLane lane;
                 lane.id = makeId ("au");
                 lane.target = t;
                 p.automation.push_back (lane);
                 return CommandResult::success (object ({ { "lane", lane.id }, { "existed", false } }));
             } });

    r.add ({ "automation.setPoints", "Automação"_t,
             schema ({ { "lane", "string", true, "Id da curva (de automation.addLane)"_t },
                       { "points", "array", true, "Lista de { t, v, tension? }: tempo e posição do knob, 0 a 1. Em vez de v, pode mandar value, na unidade do parâmetro (dB, Hz...). tension (-1 a 1, 0 = reta) dobra o trecho até o próximo ponto"_t },
                       { "unit", "string", false, "Unidade de t: ticks (960 por tempo, padrão), steps, beats ou bars"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* lane = p.findLane (params::string (a, "lane"));
                 auto* list = a["points"].getArray();

                 if (lane == nullptr)
                     return CommandResult::fail ("Curva de automação não encontrada."_t);

                 const auto range = automation::rangeFor (p, lane->target);

                 if (list == nullptr || ! range.has_value())
                     return CommandResult::fail ("Informe os pontos em \"points\"."_t);

                 lane->points.clear();

                 for (auto& pt : *list)
                 {
                     const float v = pt.hasProperty ("v") ? (float) field (pt, "v", 0.0)
                                                          : range->toNormalised ((float) field (pt, "value", range->min));
                     lane->points.push_back ({ toTicks (a, field (pt, "t", 0.0)), v, tensionOf (pt) });   // o normalise ordena, limita e tira repetidos
                 }

                 return CommandResult::success();
             } });

    r.add ({ "automation.removeLane", "Apagar automação"_t,
             schema ({ { "lane", "string", true, "Id da curva"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& lanes = c.model.data().automation;
                 const auto id = params::string (a, "lane");
                 const auto before = lanes.size();
                 std::erase_if (lanes, [&id] (const AutomationLane& l) { return l.id == id; });
                 return lanes.size() < before ? CommandResult::success() : CommandResult::fail ("Curva de automação não encontrada."_t);
             } });

    r.add ({ "automation.list", "Curvas de automação"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 const auto& p = c.model.get();
                 juce::Array<juce::var> lanes;

                 for (auto& lane : p.automation)
                 {
                     const auto range = automation::rangeFor (p, lane.target).value_or (automation::Range());
                     juce::Array<juce::var> points;

                     for (auto& pt : lane.points)
                         points.add (object ({ { "t", pt.t }, { "v", pt.v }, { "value", range.fromNormalised (pt.v) }, { "tension", pt.tension } }));

                     juce::Array<juce::var> clips;

                     for (auto& clip : lane.clips)
                     {
                         juce::Array<juce::var> copies;

                         for (const int s : clip.copies)
                             copies.add (s);

                         clips.add (object ({ { "from", clip.from }, { "to", clip.to }, { "copies", copies } }));
                     }

                     lanes.add (object ({ { "id", lane.id }, { "target", targetVar (lane.target) },
                                          { "name", describe (p, c.app, lane.target) }, { "points", points }, { "clips", clips } }));
                 }

                 return CommandResult::success (object ({ { "lanes", lanes }, { "recording", c.app.isAutomationRecording() } }));
             } });

    // uma ou mais passadas viram curva (o automation.recordPass e o automation.capture)
    const auto recordPasses = [] (CommandContext& c, const juce::var& a)
    {
        auto& p = c.model.data();
        auto* passes = a["passes"].getArray();

        if (passes == nullptr || passes->isEmpty())
            return CommandResult::fail ("Informe as passadas em \"passes\"."_t);

        const bool reduce = params::boolean (a, "reduce", true);
        juce::Array<juce::var> written;

        for (auto& pass : *passes)
        {
            const auto t = targetFrom (pass["target"]);
            const auto range = automation::rangeFor (p, t);
            auto* list = pass["points"].getArray();

            if (! range.has_value())
                return CommandResult::fail ("Alvo de automação não encontrado (veja automation.targets)."_t);

            if (list == nullptr || list->isEmpty())
                return CommandResult::fail ("Cada passada precisa de pontos em \"points\"."_t);

            if (auto* plugin = pluginFor (c.app, t); plugin != nullptr && t.param.getIntValue() >= plugin->getParameters().size())
                return CommandResult::fail ("Esse plugin não tem o parâmetro "_t + t.param + ".");

            std::vector<automation::Point> points;

            for (auto& pt : *list)
            {
                const float v = pt.hasProperty ("v") ? (float) field (pt, "v", 0.0)
                                                     : range->toNormalised ((float) field (pt, "value", range->min));
                points.push_back ({ toTicks (a, field (pt, "t", 0.0)), v });
            }

            points = automation::cleanPoints (std::move (points), maxTimelineTicks);

            if (points.empty())
                return CommandResult::fail ("Os pontos ficaram fora da música."_t);

            if (reduce)
                points = automation::reduce (points);

            const int from = pass.hasProperty ("from") ? toTicks (a, field (pass, "from", 0.0)) : points.front().t;
            const int to = pass.hasProperty ("to") ? toTicks (a, field (pass, "to", 0.0)) : points.back().t;

            if (to < from)
                return CommandResult::fail ("\"to\" vem antes de \"from\"."_t);

            if (std::none_of (points.begin(), points.end(), [from, to] (const automation::Point& pt) { return pt.t >= from && pt.t <= to; }))
                return CommandResult::fail ("Nenhum ponto da passada cai entre \"from\" e \"to\"."_t);

            auto* lane = [&]() -> AutomationLane*
            {
                for (auto& l : p.automation)
                    if (l.target.key() == t.key())
                        return &l;

                AutomationLane fresh;
                fresh.id = makeId ("au");
                fresh.target = t;
                p.automation.push_back (fresh);
                return &p.automation.back();
            }();

            std::vector<automation::Point> old = automation::pointsOf (*lane);
            lane->points.clear();

            for (auto& pt : automation::replaceRange (old, points, from, to))
                lane->points.push_back ({ pt.t, pt.v, pt.tension });

            if (pass.hasProperty ("base"))
                setBase (p, t, (float) field (pass, "base", 0.0));

            written.add (object ({ { "lane", lane->id }, { "points", (int) lane->points.size() }, { "from", from }, { "to", to } }));
        }

        return CommandResult::success (object ({ { "lanes", written } }));
    };

    r.add ({ "automation.recordPass", "Gravar automação"_t,
             schema ({ { "passes", "array", true, "Lista de { target, points: [{ t, v | value }], from?, to?, base? }: o que um controle fez numa "
                                                  "passada. A curva do alvo (criada se não existe) troca o trecho de from a to (padrão: do primeiro ao "
                                                  "último ponto) pelos pontos, reduzidos ao que muda o som; fora dele fica como estava. base (opcional, "
                                                  "na unidade do parâmetro) é o valor do knob fora da curva, para volume, pan e efeito nativo"_t },
                       { "unit", "string", false, "Unidade de t, from e to: ticks (padrão), steps, beats ou bars"_t },
                       { "reduce", "boolean", false, "Reduzir os pontos (padrão true): tira os que a reta entre os vizinhos explica (0,4% do knob)"_t } }), true,
             [recordPasses] (CommandContext& c, const juce::var& a) { return recordPasses (c, a); } });

    // (22/12, pesquisa FL/Ableton item 7) Capturar automação: o que os controles fizeram com a música tocando no SONG e o
    // modo de gravar desligado vira curva, como se tivesse sido gravado. Um passo de desfazer.
    r.add ({ "automation.capture", "Capturar automação"_t, schema ({}), true,
             [recordPasses] (CommandContext& c, const juce::var&)
             {
                 const auto passes = c.app.capturedAutomation();

                 if (passes.isEmpty())
                     return CommandResult::fail ("Nada para capturar: com a música tocando no SONG e o AUTO desligado, mexa num fader, "
                                                 "num pan ou num knob de efeito, e capture depois."_t);

                 c.app.rememberCapturedPluginBases();   // antes: a primeira curva do VST3 guardaria o valor do fim da mão
                 auto result = recordPasses (c, object ({ { "passes", passes } }));

                 if (result.ok)
                     c.app.clearCapturedAutomation();
                 else
                     c.app.forgetCapturedPluginBases();   // capturar de novo sem mexer não repete a mesma curva

                 return result;
             } });

    r.add ({ "automation.setTension", "Curvar a automação"_t,
             schema ({ { "lane", "string", true, "Id da curva"_t },
                       { "t", "number", true, "Tempo do ponto onde o trecho começa (o trecho vai até o ponto seguinte)"_t },
                       { "tension", "number", true, "De -1 a 1: positiva segura no valor do começo e corre no fim, negativa o contrário, 0 é reta"_t },
                       { "unit", "string", false, "Unidade de t: ticks (padrão), steps, beats ou bars"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* lane = c.model.data().findLane (params::string (a, "lane"));

                 if (lane == nullptr)
                     return CommandResult::fail ("Curva de automação não encontrada."_t);

                 if (! params::has (a, "t") || ! params::has (a, "tension"))
                     return CommandResult::fail ("Informe \"t\" (o ponto onde o trecho começa) e \"tension\"."_t);

                 const int t = toTicks (a, field (a, "t", 0.0));

                 for (size_t i = 0; i + 1 < lane->points.size(); ++i)
                 {
                     if (lane->points[i].t == t)
                     {
                         lane->points[i].tension = (float) juce::jlimit (-1.0, 1.0, field (a, "tension", 0.0));
                         return CommandResult::success();
                     }
                 }

                 return CommandResult::fail ("Não há trecho que comece nesse ponto (o último ponto não tem trecho depois)."_t);
             } });

    // Formas prontas (07/12, pesquisa da comunidade): o trecho de from a to vira seno, triângulo, rampa, quadrada ou
    // aleatório, um ciclo a cada `cycle`; fora do trecho a curva fica como estava. Um passo de desfazer.
    r.add ({ "automation.shape", "Forma na automação (LFO)"_t,
             schema ({ { "lane", "string", true, "Id da curva"_t },
                       { "shape", "string", true, "sine, triangle, rampUp, rampDown, square ou random"_t },
                       { "from", "number", false, "Começo do trecho (padrão 0)"_t },
                       { "to", "number", false, "Fim do trecho (padrão: o fim da música)"_t },
                       { "cycle", "number", false, "Tamanho de um ciclo (padrão: 1 tempo)"_t },
                       { "unit", "string", false, "Unidade de from, to e cycle: ticks (padrão), steps, beats ou bars"_t },
                       { "min", "number", false, "Posição mais baixa do knob, 0 a 1 (padrão 0)"_t },
                       { "max", "number", false, "Posição mais alta do knob, 0 a 1 (padrão 1)"_t },
                       { "seed", "integer", false, "random: semente (o mesmo número dá a mesma forma)"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto& p = c.model.data();
                 auto* lane = p.findLane (params::string (a, "lane"));

                 if (lane == nullptr)
                     return CommandResult::fail ("Curva de automação não encontrada."_t);

                 const auto shape = params::string (a, "shape");
                 const int from = params::has (a, "from") ? toTicks (a, field (a, "from", 0.0)) : 0;
                 const int to = params::has (a, "to") ? toTicks (a, field (a, "to", 0.0)) : p.songEndTicks();
                 const int cycle = params::has (a, "cycle") ? toTicks (a, field (a, "cycle", 1.0)) : ticksPerBeat;
                 const float lo = (float) juce::jlimit (0.0, 1.0, field (a, "min", 0.0));
                 const float hi = (float) juce::jlimit (0.0, 1.0, field (a, "max", 1.0));

                 if (! juce::StringArray { "sine", "triangle", "rampUp", "rampDown", "square", "random" }.contains (shape))
                     return CommandResult::fail ("Forma desconhecida: "_t + shape + ". Use sine, triangle, rampUp, rampDown, square ou random."_t);
                 if (to <= from)
                     return CommandResult::fail ("O fim do trecho precisa vir depois do começo."_t);
                 if (cycle < ticksPerStep / 2)
                     return CommandResult::fail ("Ciclo curto demais: o menor é meio passo (1/32)."_t);

                 const auto made = automation::shapePoints (shape.toStdString(), from, to, cycle, lo, hi,
                                                            (std::uint32_t) params::number (a, "seed", 1));

                 if (made.empty())
                     return CommandResult::fail ("Trecho longo demais para esse ciclo: use um ciclo maior ou um trecho menor."_t);

                 // (29/12) pelo replaceRange, como a gravação: com os pontos de emenda, fora do trecho a curva soa como
                 // antes (só apagar e pôr os pontos novos fazia os vizinhos irem em rampa até o começo da forma)
                 std::vector<automation::Point> shaped;

                 for (auto& pt : made)
                     shaped.push_back ({ pt.t, pt.v, 0.0f });

                 const auto old = automation::pointsOf (*lane);
                 lane->points.clear();

                 for (auto& pt : automation::replaceRange (old, shaped, from, to))
                     lane->points.push_back ({ pt.t, pt.v, pt.tension });
                 return CommandResult::success (object ({ { "points", (int) made.size() }, { "from", from }, { "to", to } }));
             } });

    // Clip de automação (22/12): o trecho de from a to repete `times` vezes logo depois dele, ligado (mexer na origem
    // muda as cópias). O mesmo trecho de novo troca as cópias; times 0 solta o clip (os pontos ficam). Um desfazer.
    r.add ({ "automation.repeat", "Repetir trecho da automação (clip)"_t,
             schema ({ { "lane", "string", true, "Id da curva"_t },
                       { "from", "number", true, "Começo do trecho"_t },
                       { "to", "number", true, "Fim do trecho (a primeira cópia começa aqui)"_t },
                       { "times", "integer", false, "Quantas cópias seguidas (padrão 1, até 256; 0 solta o clip)"_t },
                       { "at", "number", false, "Onde a primeira cópia começa (padrão: no fim do trecho)"_t },
                       { "unit", "string", false, "Unidade de from, to e at: ticks (padrão), steps, beats ou bars"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* lane = c.model.data().findLane (params::string (a, "lane"));

                 if (lane == nullptr)
                     return CommandResult::fail ("Curva de automação não encontrada."_t);

                 const int from = toTicks (a, field (a, "from", 0.0));
                 const int to = toTicks (a, field (a, "to", 0.0));
                 const int times = (int) params::number (a, "times", 1);
                 const int at = params::has (a, "at") ? toTicks (a, field (a, "at", 0.0)) : to;

                 if (to - from < ticksPerStep / 2 || from < 0)
                     return CommandResult::fail ("O trecho precisa de ao menos meio passo (1/32), com o fim depois do começo."_t);
                 if (times < 0 || times > 256)
                     return CommandResult::fail ("Repita de 0 a 256 vezes."_t);
                 if (at < to && at + (to - from) > from)
                     return CommandResult::fail ("A cópia não pode cobrir o próprio trecho."_t);
                 if ((juce::int64) at + (juce::int64) times * (to - from) > maxTimelineTicks)
                     return CommandResult::fail ("As cópias passam do fim da linha do tempo."_t);

                 std::erase_if (lane->clips, [from, to] (const AutomationClip& k) { return k.from == from && k.to == to; });

                 if (times > 0)
                 {
                     AutomationClip clip { from, to, {} };

                     for (int k = 0; k < times; ++k)
                         clip.copies.push_back (at + k * (to - from));

                     lane->clips.push_back (std::move (clip));
                 }

                 return CommandResult::success (object ({ { "copies", times }, { "length", to - from } }));
             } });

    r.add ({ "automation.unlinkClips", "Soltar os clips da automação"_t,
             schema ({ { "lane", "string", true, "Id da curva"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* lane = c.model.data().findLane (params::string (a, "lane"));

                 if (lane == nullptr)
                     return CommandResult::fail ("Curva de automação não encontrada."_t);

                 const int count = (int) lane->clips.size();
                 lane->clips.clear();   // os pontos das cópias ficam: cada trecho passa a ser editado sozinho
                 return CommandResult::success (object ({ { "unlinked", count } }));
             } });

    r.add ({ "automation.setRecording", "Gravar automação (modo)"_t,
             schema ({ { "on", "boolean", true, "Ligado: no play do modo SONG, mexer num knob, fader ou controlador MIDI escreve a curva dele"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 if (! c.app.canRecordAutomation())
                     return CommandResult::fail ("Gravar automação não está disponível aqui."_t);

                 c.app.setAutomationRecording (params::boolean (a, "on", false));
                 return CommandResult::success (object ({ { "recording", c.app.isAutomationRecording() } }));
             } });

    r.add ({ "automation.targets", "Parâmetros automatizáveis"_t,
             schema ({ { "track", "string", false, "Id da trilha do mixer: volume, pan e os parâmetros dos efeitos dela"_t },
                       { "channel", "string", false, "Id do canal: os parâmetros do instrumento VST3 dele"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto& p = c.model.get();
                 juce::Array<juce::var> list;

                 if (params::has (a, "track"))
                 {
                     auto* m = p.findMixer (params::string (a, "track"));

                     if (m == nullptr)
                         return CommandResult::fail ("Trilha do mixer não encontrada."_t);

                     AutomationTarget t;
                     t.kind = "mixer";
                     t.track = m->id;
                     t.param = "volume";
                     list.add (targetInfo (p, c.app, t, *automation::rangeFor (p, t), m->volumeDb, "dB"));
                     t.param = "pan";
                     list.add (targetInfo (p, c.app, t, *automation::rangeFor (p, t), m->pan, {}));

                     // o andamento da música mora no master (08/12)
                     if (m->id == masterTrackId)
                     {
                         const auto tempo = automation::tempoTarget();
                         list.add (targetInfo (p, c.app, tempo, automation::tempoRange(), (float) p.bpm, "BPM"));
                     }

                     for (auto& ins : m->inserts)
                     {
                         t.kind = "insert";
                         t.insert = ins.id;

                         if (auto* info = dsp::findEffect (ins.type.toStdString()); info != nullptr && ins.kind == "whynot")
                         {
                             for (auto& param : info->params)
                             {
                                 if (param.hidden)
                                     continue;

                                 t.param = param.id;
                                 auto it = ins.params.find (param.id);
                                 list.add (targetInfo (p, c.app, t, automation::rangeOf (param), it != ins.params.end() ? it->second : param.def,
                                                       juce::String::fromUTF8 (param.unit)));
                             }
                         }
                         else if (auto* plugin = c.app.insertPluginInstance (m->id, ins.id))
                         {
                             const auto& pluginParams = plugin->getParameters();

                             for (int i = 0; i < pluginParams.size(); ++i)
                             {
                                 t.param = juce::String (i);
                                 list.add (targetInfo (p, c.app, t, automation::pluginRange(), pluginParams[i]->getValue(), {}));
                             }
                         }
                     }
                 }
                 else if (params::has (a, "channel"))
                 {
                     auto* ch = p.findChannel (params::string (a, "channel"));
                     auto* plugin = ch != nullptr ? c.app.channelPlugin (ch->id) : nullptr;

                     if (ch == nullptr || ! ch->isPlugin())
                         return CommandResult::fail ("Canal de instrumento VST3 não encontrado."_t);

                     if (plugin == nullptr)
                         return CommandResult::fail ("O plugin desse canal não está aberto."_t);

                     AutomationTarget t;
                     t.kind = "channel";
                     t.channel = ch->id;
                     const auto& pluginParams = plugin->getParameters();

                     for (int i = 0; i < pluginParams.size(); ++i)
                     {
                         t.param = juce::String (i);
                         list.add (targetInfo (p, c.app, t, automation::pluginRange(), pluginParams[i]->getValue(), {}));
                     }
                 }
                 else
                 {
                     return CommandResult::fail ("Informe \"track\" ou \"channel\"."_t);
                 }

                 return CommandResult::success (object ({ { "targets", list } }));
             } });
}

} // namespace whynot
