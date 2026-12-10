#include "CommandRegistry.h"
#include "../app/KeyMap.h"

namespace whynot
{

namespace
{
    using params::schema;

    juce::var args (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();
        for (auto& [k, v] : kv) o->setProperty (k, v);
        return juce::var (o);
    }
}

void registerDeviceCommands (CommandRegistry& r)
{
    r.add ({ "audio.devices", "Placa de som", schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 return CommandResult::success (c.app.audioDeviceInfo());
             } });

    r.add ({ "audio.setDevice", "Escolher placa de som",
             schema ({ { "type", "string", false, "Tipo de driver: \"Windows Audio\", \"ASIO\"... (padrão = o atual)"_t },
                       { "device", "string", false, "Nome do aparelho de saída (padrão = o primeiro do tipo)"_t },
                       { "sampleRate", "number", false, "Taxa de amostragem em Hz (padrão = a atual)"_t },
                       { "bufferSize", "integer", false, "Buffer em amostras: menor = menos atraso, mais CPU (padrão = o atual)"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto res = c.app.setAudioDevice (params::string (a, "type"), params::string (a, "device"),
                                                        params::number (a, "sampleRate", 0.0), (int) params::number (a, "bufferSize", 0));
                 return res.wasOk() ? CommandResult::success (c.app.audioDeviceInfo()) : CommandResult::fail (res.getErrorMessage());
             } });

    r.add ({ "midi.inputs", "Entradas MIDI", schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 auto o = new juce::DynamicObject();
                 o->setProperty ("inputs", c.app.midiInputs());
                 o->setProperty ("liveChannel", c.app.liveChannel());
                 return CommandResult::success (juce::var (o));
             } });

    r.add ({ "midi.setInputEnabled", "Ligar entrada MIDI",
             schema ({ { "input", "string", true, "Nome ou id da entrada MIDI"_t },
                       { "on", "boolean", false, "true = liga (padrão)"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto name = params::string (a, "input");
                 return c.app.setMidiInputEnabled (name, params::boolean (a, "on", true))
                          ? CommandResult::success()
                          : CommandResult::fail ("Entrada MIDI não encontrada: "_t + name);
             } });

    r.add ({ "midi.setLiveChannel", "Canal que toca ao vivo",
             schema ({ { "channel", "string", true, "Id do canal que recebe o controlador e o teclado do computador"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto id = params::string (a, "channel");
                 const auto* ch = c.model.get().findChannel (id);

                 if (ch == nullptr || ch->isAudio())
                     return CommandResult::fail ("Canal não encontrado (canais de áudio não tocam notas)."_t);

                 c.app.setLiveChannel (id);
                 return CommandResult::success();
             } });

    r.add ({ "live.note", "Tocar nota ao vivo",
             schema ({ { "key", "integer", true, "Nota MIDI (60 = Dó central)"_t },
                       { "on", "boolean", false, "true = aperta (padrão), false = solta"_t },
                       { "velocity", "integer", false, "Força 1-127 (padrão 100)"_t },
                       { "channel", "string", false, "Id do canal; padrão = o canal ao vivo"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const int key = (int) params::number (a, "key", -1);

                 if (! juce::isPositiveAndBelow (key, 128))
                     return CommandResult::fail ("A nota precisa estar entre 0 e 127.");

                 const bool ok = c.app.liveNote (params::string (a, "channel"), key,
                                                 juce::jlimit (1, 127, (int) params::number (a, "velocity", 100)),
                                                 params::boolean (a, "on", true));
                 return ok ? CommandResult::success() : CommandResult::fail ("Esse canal não toca notas agora."_t);
             } });

    // gravação passo a passo (07/12, docs/fl-x-whynot-2026-12.md): o teclado põe a nota no cursor e o cursor anda
    r.add ({ "pianoroll.stepRecord", "Gravação passo a passo"_t,
             schema ({ { "on", "boolean", false, "Liga ou desliga; ausente = só lê o estado"_t },
                       { "channel", "string", false, "Canal que recebe as notas (vira o canal ao vivo); padrão = o canal ao vivo"_t },
                       { "at", "integer", false, "Onde o cursor está, em ticks do padrão (960 por tempo)"_t },
                       { "length", "integer", false, "Duração de cada nota e o tamanho do passo, em ticks (padrão 240 = 1/16)"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto s = c.app.stepRecord();

                 if (const auto id = params::string (a, "channel"); id.isNotEmpty())
                 {
                     const auto* ch = c.model.get().findChannel (id);

                     if (ch == nullptr || ch->isAudio())
                         return CommandResult::fail ("Canal não encontrado (canais de áudio não tocam notas)."_t);

                     c.app.setLiveChannel (id);
                 }

                 if (a.hasProperty ("length"))
                 {
                     const int length = (int) params::number (a, "length", 0);

                     if (length < 1 || length > 4 * 960 * 4)
                         return CommandResult::fail ("O passo precisa ter de 1 tick a 4 compassos."_t);

                     s.length = length;
                 }

                 s.at = juce::jmax (0, (int) params::number (a, "at", s.at));
                 s.on = params::boolean (a, "on", s.on);

                 if (s.on && c.app.liveChannel().isEmpty())
                     return CommandResult::fail ("Escolha o canal que recebe as notas."_t);

                 c.app.setStepRecord (s);
                 return CommandResult::success (args ({ { "on", s.on }, { "at", s.at }, { "length", s.length },
                                                        { "channel", c.app.liveChannel() } }));
             } });

    r.add ({ "live.setScaleSnap", "Encaixar na escala ao tocar"_t,
             schema ({ { "on", "boolean", false, "true liga, false desliga; ausente = alterna"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 // as notas do teclado do computador e do live.note caem na escala do projeto (08/12)
                 c.app.setLiveScaleSnap (a.hasProperty ("on") ? params::boolean (a, "on", true) : ! c.app.liveScaleSnap());
                 const auto& p = c.model.get();
                 auto o = new juce::DynamicObject();
                 o->setProperty ("on", c.app.liveScaleSnap());
                 o->setProperty ("keyRoot", p.keyRoot);
                 o->setProperty ("scale", p.scale);
                 return CommandResult::success (juce::var (o));
             } });

    //==========================================================================
    // Atalhos de teclado
    r.add ({ "shortcuts.list", "Atalhos de teclado", schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 auto* keys = c.app.keyMap();
                 return keys != nullptr ? CommandResult::success (keys->toVar()) : CommandResult::fail ("Sem atalhos neste modo.");
             } });

    r.add ({ "shortcuts.setPreset", "Escolher preset de atalhos",
             schema ({ { "preset", "string", true, "fl (estilo FL Studio) ou whynot (Ctrl+N novo projeto)" } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* keys = c.app.keyMap();
                 const auto name = params::string (a, "preset");

                 if (keys == nullptr || ! KeyMap::presetNames().contains (name))
                     return CommandResult::fail ("Preset desconhecido: "_t + name + " (use fl ou whynot).");

                 keys->setPreset (name);
                 c.app.shortcutsChanged();
                 return CommandResult::success (keys->toVar());
             } });

    r.add ({ "shortcuts.set", "Trocar atalho",
             schema ({ { "action", "string", true, "Id da ação (ver shortcuts.list)"_t },
                       { "keys", "array", false, "Teclas, como \"Ctrl+Shift+R\" ou \"Alt+F8\"; vazio = sem atalho; ausente = volta ao preset"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* keys = c.app.keyMap();
                 const auto action = params::string (a, "action");

                 if (keys == nullptr || KeyMap::findAction (action) == nullptr)
                     return CommandResult::fail ("Ação desconhecida: "_t + action);

                 if (! params::has (a, "keys"))
                 {
                     keys->resetAction (action);
                 }
                 else
                 {
                     juce::Array<juce::KeyPress> list;

                     if (auto* items = a["keys"].getArray())
                     {
                         for (auto& k : *items)
                         {
                             const auto kp = KeyMap::parse (k.toString());

                             if (! kp.isValid())
                                 return CommandResult::fail ("Não entendi a tecla \""_t + k.toString() + "\".");

                             list.add (kp);
                         }
                     }

                     keys->setKeys (action, list);
                 }

                 c.app.shortcutsChanged();
                 return CommandResult::success (keys->toVar());
             } });
}

} // namespace whynot
