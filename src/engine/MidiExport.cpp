#include "MidiExport.h"
#include "Projector.h"
#include "../automation/AutomationTarget.h"
#include "../model/NoteCurves.h"

namespace whynot
{

namespace
{
    /** O alcance do pitch bend no começo da trilha (RPN 0), para quem lê o MIDI dobrar o mesmo tanto. */
    void addBendRange (juce::MidiMessageSequence& seq, int semitones)
    {
        seq.addEvent (juce::MidiMessage::controllerEvent (1, 101, 0), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (1, 100, 0), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (1, 6, semitones), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (1, 38, 0), 0.0);
        seq.addEvent (juce::MidiMessage::controllerEvent (1, 101, 127), 0.0);   // fecha o RPN (o "nulo")
        seq.addEvent (juce::MidiMessage::controllerEvent (1, 100, 127), 0.0);
    }
}

juce::Result writeMidiFile (const Project& p, bool song, int loops, const juce::File& out, const juce::StringArray& onlyChannels)
{
    juce::MidiFile file;
    file.setTicksPerQuarterNote (ticksPerBeat);

    juce::MidiMessageSequence conductor;
    // o andamento: a curva de andamento (08/12) em degraus no MIDI, só na música (no padrão, o BPM do projeto)
    const auto map = song ? automation::tempoMap (p) : std::vector<std::pair<int, double>>();
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / (map.empty() ? p.bpm : map.front().second))), 0.0);

    auto tempoAt = [&conductor] (double tick, double bpm)
    { conductor.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / bpm)), tick); };

    for (size_t i = 0; i < map.size(); ++i)
    {
        const auto [tick, bpm] = map[i];

        if (tick > 0)
            tempoAt (tick, bpm);

        // (27/12) entre dois pontos o motor faz rampa, em degraus de 1/4 de tempo (curve 0, tracktion_Tempo.h, até 100):
        // o MIDI segue os mesmos degraus, senão tudo depois de uma rampa sai fora do lugar
        if (i + 1 < map.size() && map[i + 1].second != bpm)
        {
            const auto [nextTick, nextBpm] = map[i + 1];
            const int steps = (int) juce::jlimit (1.0, 100.0, 4.0 * (nextTick - tick) / ticksPerBeat);

            for (int k = 1; k < steps; ++k)
                tempoAt (tick + (nextTick - tick) * (double) k / steps, bpm + (nextBpm - bpm) * k / steps);
        }
    }
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (p.timeSigNum, p.timeSigDen), 0.0);
    conductor.addEvent (juce::MidiMessage::textMetaEvent (3, p.name), 0.0);   // nome da sequência
    file.addTrack (conductor);

    int written = 0;

    for (auto& c : p.channels)
    {
        if (c.isAudio() || (! onlyChannels.isEmpty() && ! onlyChannels.contains (c.id)))
            continue;

        // (início no projeto, notas relativas a ele): igual ao que o projetor monta para o motor
        std::vector<std::pair<int, std::vector<Note>>> blocks;

        if (song)
        {
            for (auto& item : p.playlistItems)
                if (item.kind == "pattern" && p.itemSounds (item) && item.playsChannel (c.id))   // bloco por canal (16/11)
                    if (auto* pat = p.findPattern (item.ref))
                        blocks.push_back ({ item.start, Projector::notesFor (p, *pat, c, item.length, item.patternOffset, Projector::usesChance (*pat, c.id) ? item.start - item.patternOffset : 0) });
        }
        else if (auto* pat = p.currentPatternPtr())
        {
            blocks.push_back ({ 0, Projector::notesFor (p, *pat, c, pat->lengthTicks() * juce::jmax (1, loops)) });
        }

        // o glide do 808 sai como pitch bend, não como notas sobrepostas (26/10); (29/12) no andamento do começo do
        // bloco, pela curva (entre dois pontos, a rampa)
        auto bpmAtTick = [&map, &p] (int tick)
        {
            double bpm = map.empty() ? p.bpm : map.front().second;

            for (size_t i = 0; i < map.size() && map[i].first <= tick; ++i)
                bpm = i + 1 < map.size() && map[i + 1].first > tick && map[i + 1].first > map[i].first
                          ? map[i].second + (map[i + 1].second - map[i].second) * (tick - map[i].first) / (double) (map[i + 1].first - map[i].first)
                          : map[i].second;

            return juce::jmax (1.0, bpm);
        };

        if (c.mono)
            for (auto& block : blocks)
                block.second = curves::glidesAsBend (block.second, secondsToTicks (c.glideMs / 1000.0, bpmAtTick (block.first)), curves::maxBendSemis);

        juce::MidiMessageSequence seq;
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, c.name), 0.0);   // nome da faixa

        // O alcance do pitch bend da trilha: o menor número inteiro de semitons em que cabe a maior curva (2 = o
        // padrão do MIDI, que não precisa de RPN).
        float maxBend = 0.0f;

        for (auto& block : blocks)
            maxBend = std::max (maxBend, curves::maxBend (block.second));

        const int range = juce::jlimit (2, 24, (int) std::ceil (maxBend - 0.001f));

        if (range != 2)
            addBendRange (seq, range);

        // (30/12) o descanso, como o restPitch/restMod do projetor: num canal que tem curva em algum bloco, o bloco sem
        // curva zera o pitch wheel e o CC1 no começo da primeira nota (antes, o bloco seguinte a um que terminou dobrado
        // saía desafinado no arquivo)
        auto hasCurve = [] (const std::vector<Note>& notes, curves::Kind k)
        {
            return std::any_of (notes.begin(), notes.end(), [k] (const Note& n) { return ! curves::of (n, k).empty() && n.length > 0; });
        };
        const bool anyPitch = std::any_of (blocks.begin(), blocks.end(), [&] (const auto& b) { return hasCurve (b.second, curves::Kind::pitch); });
        const bool anyMod = std::any_of (blocks.begin(), blocks.end(), [&] (const auto& b) { return hasCurve (b.second, curves::Kind::mod); });

        // Na mesma tecla, a nota não pode passar do começo da próxima: o note-off atrasado (legato do slide) cortaria a
        // nota nova no programa que lê o MIDI. (leva 45) No canal inteiro, não só dentro do bloco: dois blocos que se
        // sobrepõem em faixas diferentes também se cortam.
        std::map<int, std::vector<std::pair<int, const Note*>>> byKey;

        for (auto& [start, notes] : blocks)
        {
            // as curvas: as mesmas contas do projetor (o que toca é o que sai). Antes das notas: no mesmo tick, o
            // pitch wheel chega antes do note-on, e o synth que suaviza o bend não começa a nota no bend antigo.
            for (auto& e : curves::controlEvents (notes, curves::Kind::pitch, (float) range))
                seq.addEvent (juce::MidiMessage::pitchWheel (1, e.value), start + e.t);

            for (auto& e : curves::controlEvents (notes, curves::Kind::mod))
                seq.addEvent (juce::MidiMessage::controllerEvent (1, 1, e.value), start + e.t);

            if (! notes.empty())
            {
                const int first = std::min_element (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; })->start;

                if (anyPitch && ! hasCurve (notes, curves::Kind::pitch))
                    seq.addEvent (juce::MidiMessage::pitchWheel (1, 8192), start + first);

                if (anyMod && ! hasCurve (notes, curves::Kind::mod))
                    seq.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), start + first);
            }

            for (auto& n : notes)
                byKey[n.key].push_back ({ start + n.start, &n });
        }

        for (auto& [key, list] : byKey)
        {
            std::stable_sort (list.begin(), list.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

            for (size_t i = 0; i < list.size(); ++i)
            {
                const auto& n = *list[i].second;
                const int on = list[i].first;

                if (i + 1 < list.size() && list[i + 1].first <= on)
                    continue;   // duas notas na mesma tecla e no mesmo tick (passo + piano roll, ou dois blocos): fica a última

                int length = juce::jmax (1, n.length);

                if (i + 1 < list.size())
                    length = juce::jmax (1, juce::jmin (length, list[i + 1].first - on));

                seq.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) juce::jlimit (1, 127, n.velocity)), on);
                seq.addEvent (juce::MidiMessage::noteOff (1, key), on + length);
            }
        }

        if (seq.getNumEvents() <= 1)
            continue;   // canal sem nenhuma nota

        seq.updateMatchedPairs();
        file.addTrack (seq);
        ++written;
    }

    if (written == 0)
        return juce::Result::fail ("Não há notas para exportar em MIDI."_t);

    out.getParentDirectory().createDirectory();
    out.deleteFile();
    juce::FileOutputStream stream (out);

    if (! stream.openedOk() || ! file.writeTo (stream, 1))
        return juce::Result::fail ("Não consegui gravar o MIDI em "_t + out.getFullPathName());

    return juce::Result::ok();
}

} // namespace whynot
