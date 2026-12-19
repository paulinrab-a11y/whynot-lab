#include "CommandRegistry.h"
#include "../engine/Exporter.h"
#include "../engine/MidiExport.h"

namespace whynot
{

namespace
{
    using params::schema;

    CommandResult fromResult (const juce::Result& r, juce::var value = {})
    {
        return r.wasOk() ? CommandResult::success (std::move (value)) : CommandResult::fail (r.getErrorMessage());
    }

    juce::var producerTagResult (const ProducerTag& t)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("on", t.on);
        o->setProperty ("path", t.path);
        o->setProperty ("everyBars", t.everyBars);
        o->setProperty ("gainDb", t.gainDb);
        return juce::var (o);
    }

    juce::var pathResult (const juce::File& f)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("path", f.getFullPathName());
        return juce::var (o);
    }

    // (31/12) o export direto devolve o aviso do clipe, como o export.status do de fundo. Chamar depois do export.
    CommandResult exported (CommandContext& c, const juce::Result& r, const juce::File& f)
    {
        if (r.failed())
            return CommandResult::fail (r.getErrorMessage());

        auto v = pathResult (f);

        if (const auto warning = c.app.takeExportWarning(); warning.isNotEmpty())
            v.getDynamicObject()->setProperty ("warning", warning);

        return CommandResult::success (v);
    }

    // "what" e "loops" valem igual para WAV, MP3, MIDI e stems
    bool songFrom (CommandContext& c, const juce::var& a)
    {
        return params::string (a, "what", c.model.get().songMode ? "song" : "pattern") == "song";
    }

    int loopsFrom (const juce::var& a)   { return juce::jlimit (1, 64, (int) params::number (a, "loops", 4)); }

    // "from"/"to" (ticks): só um trecho da música; precisa de "background": true. Devolve o erro (vazio = ok):
    // (24/12) só o from, ou o to antes do from, exportava a música inteira calado
    juce::String rangeFrom (const juce::var& a, AppServices::BackgroundExport& request)
    {
        if (! params::has (a, "from") && ! params::has (a, "to"))
            return {};

        request.fromTicks = juce::jmax (0, (int) params::number (a, "from", 0));
        request.toTicks = juce::jmax (0, (int) params::number (a, "to", 0));

        if (! params::has (a, "from") || ! params::has (a, "to") || request.toTicks <= request.fromTicks)
            return "Um trecho precisa de \"from\" e \"to\", com o to depois do from (em ticks)."_t;

        return {};
    }

    // "background": true começa a exportação e volta na hora; o andamento sai no export.status
    CommandResult startInBackground (CommandContext& c, AppServices::BackgroundExport request)
    {
        const auto r = c.app.startBackgroundExport (request);

        if (r.failed())
            return CommandResult::fail (r.getErrorMessage());

        return CommandResult::success (c.app.backgroundExportStatus());
    }
}

void registerExportCommands (CommandRegistry& r)
{
    r.add ({ "project.exportMp3", "Exportar MP3",
             schema ({ { "path", "string", true, "Arquivo .mp3 de saída"_t },
                       { "what", "string", false, "pattern (padrão atual) ou song (playlist inteira); padrão = o modo PAT/SONG atual"_t },
                       { "loops", "integer", false, "Padrão: quantas vezes repetir (padrão 4)"_t },
                       { "bitrate", "integer", false, "kbps em taxa constante: 128, 192, 256 ou 320 (padrão 320)"_t },
                       { "vbr", "boolean", false, "Taxa variável (qualidade máxima do LAME) em vez de constante"_t },
                       { "background", "boolean", false, "true = começa e volta na hora; o andamento sai no export.status"_t },
                       { "from", "number", false, "Só um trecho da música (SONG): início em ticks; precisa de background"_t },
                       { "to", "number", false, "Fim do trecho, em ticks"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File file (params::string (a, "path"));

                 if (file == juce::File())
                     return CommandResult::fail ("Escolha onde salvar o MP3.");

                 const int bitrate = juce::jlimit (32, 320, (int) params::number (a, "bitrate", 320));
                 const auto out = file.withFileExtension ("mp3");

                 if (params::boolean (a, "background", false))
                 {
                     AppServices::BackgroundExport request;
                     request.kind = "mp3";
                     request.target = out;
                     request.loops = loopsFrom (a);
                     request.song = songFrom (c, a);
                     request.bitrateKbps = bitrate;
                     request.vbr = params::boolean (a, "vbr", false);
                     if (const auto bad = rangeFrom (a, request); bad.isNotEmpty())
                         return CommandResult::fail (bad);

                     return startInBackground (c, request);
                 }

                 if (params::has (a, "from") || params::has (a, "to"))
                     return CommandResult::fail ("Exportar um trecho precisa de \"background\": true."_t);

                 return exported (c, c.app.exportMp3 (out, loopsFrom (a), songFrom (c, a), bitrate, params::boolean (a, "vbr", false)), out);
             } });

    r.add ({ "project.exportFlac", "Exportar FLAC"_t,
             schema ({ { "path", "string", true, "Arquivo .flac de saída"_t },
                       { "what", "string", false, "pattern (padrão atual) ou song (playlist inteira); padrão = o modo PAT/SONG atual"_t },
                       { "loops", "integer", false, "Padrão: quantas vezes repetir (padrão 4)"_t },
                       { "sampleRate", "number", false, "44100, 48000 (padrão), 88200 ou 96000"_t },
                       { "bitDepth", "integer", false, "16 (com dither) ou 24 (padrão); o FLAC não guarda 32 float"_t },
                       { "background", "boolean", false, "true = começa e volta na hora; o andamento sai no export.status"_t },
                       { "from", "number", false, "Só um trecho da música (SONG): início em ticks; precisa de background"_t },
                       { "to", "number", false, "Fim do trecho, em ticks"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File file (params::string (a, "path"));

                 if (file == juce::File())
                     return CommandResult::fail ("Escolha onde salvar o FLAC."_t);

                 const double rate = params::number (a, "sampleRate", 48000.0);
                 const int bits = (int) params::number (a, "bitDepth", 24);

                 if (rate != 44100.0 && rate != 48000.0 && rate != 88200.0 && rate != 96000.0)
                     return CommandResult::fail ("Taxa de amostragem inválida: use 44100, 48000, 88200 ou 96000."_t);

                 if (bits != 16 && bits != 24)
                     return CommandResult::fail ("Bits inválidos: o FLAC sai em 16 ou 24 bits."_t);

                 const auto out = file.withFileExtension ("flac");

                 if (params::boolean (a, "background", false))
                 {
                     AppServices::BackgroundExport request;
                     request.kind = "flac";
                     request.target = out;
                     request.loops = loopsFrom (a);
                     request.song = songFrom (c, a);
                     request.sampleRate = rate;
                     request.bitDepth = bits;
                     if (const auto bad = rangeFrom (a, request); bad.isNotEmpty())
                         return CommandResult::fail (bad);

                     return startInBackground (c, request);
                 }

                 if (params::has (a, "from") || params::has (a, "to"))
                     return CommandResult::fail ("Exportar um trecho precisa de \"background\": true."_t);

                 return exported (c, c.app.exportFlac (out, loopsFrom (a), songFrom (c, a), rate, bits), out);
             } });

    r.add ({ "project.exportOgg", "Exportar OGG"_t,
             schema ({ { "path", "string", true, "Arquivo .ogg de saída (OGG Vorbis)"_t },
                       { "what", "string", false, "pattern (padrão atual) ou song (playlist inteira); padrão = o modo PAT/SONG atual"_t },
                       { "loops", "integer", false, "Padrão: quantas vezes repetir (padrão 4)"_t },
                       { "sampleRate", "number", false, "44100, 48000 (padrão), 88200 ou 96000"_t },
                       { "quality", "integer", false, "0 a 10, o Vorbis de 64 a 500 kbps em média; padrão 6 (192 kbps)"_t },
                       { "background", "boolean", false, "true = começa e volta na hora; o andamento sai no export.status"_t },
                       { "from", "number", false, "Só um trecho da música (SONG): início em ticks; precisa de background"_t },
                       { "to", "number", false, "Fim do trecho, em ticks"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File file (params::string (a, "path"));

                 if (file == juce::File())
                     return CommandResult::fail ("Escolha onde salvar o OGG."_t);

                 const double rate = params::number (a, "sampleRate", 48000.0);
                 const double quality = params::number (a, "quality", 6.0);

                 if (rate != 44100.0 && rate != 48000.0 && rate != 88200.0 && rate != 96000.0)
                     return CommandResult::fail ("Taxa de amostragem inválida: use 44100, 48000, 88200 ou 96000."_t);

                 if (! (quality >= 0.0 && quality <= 10.0) || quality != std::floor (quality))
                     return CommandResult::fail ("Qualidade inválida: o OGG vai de 0 a 10."_t);

                 const auto out = file.withFileExtension ("ogg");

                 if (params::boolean (a, "background", false))
                 {
                     AppServices::BackgroundExport request;
                     request.kind = "ogg";
                     request.target = out;
                     request.loops = loopsFrom (a);
                     request.song = songFrom (c, a);
                     request.sampleRate = rate;
                     request.oggQuality = (int) quality;
                     if (const auto bad = rangeFrom (a, request); bad.isNotEmpty())
                         return CommandResult::fail (bad);

                     return startInBackground (c, request);
                 }

                 if (params::has (a, "from") || params::has (a, "to"))
                     return CommandResult::fail ("Exportar um trecho precisa de \"background\": true."_t);

                 return exported (c, c.app.exportOgg (out, loopsFrom (a), songFrom (c, a), rate, (int) quality), out);
             } });

    r.add ({ "project.exportMidi", "Exportar MIDI",
             schema ({ { "path", "string", true, "Arquivo .mid de saída"_t },
                       { "what", "string", false, "pattern (padrão atual) ou song (playlist inteira); padrão = o modo PAT/SONG atual"_t },
                       { "loops", "integer", false, "Padrão: quantas vezes repetir (padrão 1)"_t },
                       { "channels", "array", false, "Só estes canais (ids ou nomes); ausente = todos os canais com notas"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File file (params::string (a, "path"));

                 if (file == juce::File())
                     return CommandResult::fail ("Escolha onde salvar o MIDI.");

                 // só alguns canais (07/12, pesquisa da comunidade: exportar o MIDI de um clipe/canal só)
                 juce::StringArray only;

                 if (auto* list = a["channels"].getArray())
                 {
                     for (auto& v : *list)
                     {
                         const auto key = v.toString();
                         const Channel* found = c.model.get().findChannel (key);

                         for (auto& ch : c.model.get().channels)
                             if (found == nullptr && ch.name == key)
                                 found = &ch;

                         if (found == nullptr)
                             return CommandResult::fail ("Canal não encontrado: "_t + key);
                         if (found->isAudio())
                             return CommandResult::fail ("O canal \""_t + found->name + "\" é de áudio e não tem notas para o MIDI."_t);

                         only.addIfNotAlreadyThere (found->id);
                     }

                     if (only.isEmpty())
                         return CommandResult::fail ("Informe pelo menos um canal em \"channels\" (ou tire o campo para exportar todos)."_t);
                 }

                 const auto out = file.withFileExtension ("mid");
                 const int loops = juce::jlimit (1, 64, (int) params::number (a, "loops", 1));
                 return fromResult (writeMidiFile (c.model.get(), songFrom (c, a), loops, out, only), pathResult (out));
             } });

    r.add ({ "project.exportStems", "Exportar stems",
             schema ({ { "folder", "string", true, "Pasta onde gravar um WAV por trilha"_t },
                       { "tracks", "array", false, "Ids ou nomes das trilhas de mixer; vazio = todas que recebem som"_t },
                       { "what", "string", false, "pattern ou song; padrão = o modo PAT/SONG atual"_t },
                       { "loops", "integer", false, "Padrão: quantas vezes repetir (padrão 4)"_t },
                       { "masterChain", "boolean", false, "true = cada stem passa pelos efeitos do master; padrão false (master em bypass, a soma dá a mixagem)"_t },
                       { "background", "boolean", false, "true = começa e volta na hora; o andamento sai no export.status"_t },
                       { "from", "number", false, "Só um trecho da música (SONG): início em ticks; precisa de background"_t },
                       { "to", "number", false, "Fim do trecho, em ticks"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File folder (params::string (a, "folder"));

                 if (folder == juce::File())
                     return CommandResult::fail ("Escolha a pasta dos stems.");

                 // aceita id (mx_...) ou nome da trilha
                 juce::StringArray tracks;

                 if (auto* list = a["tracks"].getArray())
                 {
                     for (auto& t : *list)
                     {
                         const auto key = t.toString();
                         const MixerTrack* found = c.model.get().findMixer (key);

                         for (auto& m : c.model.get().mixer)
                             if (found == nullptr && m.name.equalsIgnoreCase (key))
                                 found = &m;

                         if (found == nullptr || found->isMaster())
                             return CommandResult::fail ("Trilha de mixer não encontrada: "_t + key);

                         tracks.addIfNotAlreadyThere (found->id);
                     }
                 }

                 if (params::boolean (a, "background", false))
                 {
                     AppServices::BackgroundExport request;
                     request.kind = "stems";
                     request.target = folder;
                     request.loops = loopsFrom (a);
                     request.song = songFrom (c, a);
                     request.tracks = tracks;
                     request.masterChain = params::boolean (a, "masterChain", false);
                     if (const auto bad = rangeFrom (a, request); bad.isNotEmpty())
                         return CommandResult::fail (bad);

                     return startInBackground (c, request);
                 }

                 if (params::has (a, "from") || params::has (a, "to"))
                     return CommandResult::fail ("Exportar um trecho precisa de \"background\": true."_t);

                 auto result = c.app.exportStems (folder, loopsFrom (a), songFrom (c, a), tracks, params::boolean (a, "masterChain", false));

                 if (result.hasProperty ("error"))
                     return CommandResult::fail (result["error"].toString());

                 return CommandResult::success (result);
             } });

    // Exportar para vender (bloco 2, 23/10): o pacote de quem vende beat, numa ação só e em segundo plano.
    r.add ({ "project.exportPack", "Exportar para vender"_t,
             schema ({ { "folder", "string", true, "Pasta onde o pacote entra: uma pasta \"Título 140bpm Cm\" com os arquivos, e o zip ao lado"_t },
                       { "wav", "boolean", false, "O WAV limpo, 44,1 kHz / 24 bits (padrão true)"_t },
                       { "mp3", "boolean", false, "O MP3 320 kbps de divulgação, com a tag do produtor (padrão true)"_t },
                       { "stems", "boolean", false, "Os stems (trackouts), um WAV por trilha do mixer que recebe som (padrão false)"_t },
                       { "zip", "boolean", false, "Um zip da pasta, para mandar ao comprador (padrão true)"_t },
                       { "tag", "string", false, "Caminho da tag (WAV ou MP3); ausente = a tag guardada (export.setProducerTag); \"\" = sem tag"_t },
                       { "tagEvery", "number", false, "A cada quantos segundos a tag toca no MP3 (padrão 30, mínimo 5)"_t },
                       { "tagGainDb", "number", false, "Volume da tag em dB (padrão 0)"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const juce::File folder (params::string (a, "folder"));

                 if (folder == juce::File())
                     return CommandResult::fail ("Escolha a pasta do pacote."_t);

                 AppServices::BackgroundExport request;
                 request.kind = "pack";
                 request.target = folder;
                 request.song = true;
                 request.packWav = params::boolean (a, "wav", true);
                 request.packMp3 = params::boolean (a, "mp3", true);
                 request.packStems = params::boolean (a, "stems", false);
                 request.packZip = params::boolean (a, "zip", true);
                 request.tag = params::has (a, "tag") ? (params::string (a, "tag").isEmpty() ? juce::File() : juce::File (params::string (a, "tag")))
                                                      : c.app.producerTag();
                 request.tagEverySeconds = juce::jlimit (5.0, 600.0, params::number (a, "tagEvery", 30.0));
                 request.tagGainDb = (float) juce::jlimit (-24.0, 12.0, params::number (a, "tagGainDb", 0.0));

                 if (request.tag != juce::File() && ! juce::File::isAbsolutePath (request.tag.getFullPathName()))
                     return CommandResult::fail ("Informe o caminho completo da tag."_t);

                 const auto r = c.app.startBackgroundExport (request);

                 if (r.failed())
                     return CommandResult::fail (r.getErrorMessage());

                 // o mesmo nome que o app deu à pasta, para quem chamou abrir no fim
                 const auto& p = c.model.get();
                 const auto title = (p.name.isEmpty() || p.name == "Sem título"_t) && c.model.file != juce::File()
                                        ? c.model.file.getFileNameWithoutExtension() : p.name;
                 auto status = c.app.backgroundExportStatus();

                 if (auto* o = status.getDynamicObject())
                 {
                     o->setProperty ("folder", folder.getChildFile (packBaseName (p, title)).getFullPathName());
                     o->setProperty ("tagged", request.packMp3 && request.tag != juce::File());
                 }

                 return CommandResult::success (status);
             } });

    // A tag do produtor: preferência do usuário (fora do projeto e do desfazer), usada pelo project.exportPack.
    r.add ({ "export.setProducerTag", "Tag do produtor"_t,
             schema ({ { "path", "string", false, "Arquivo da tag (WAV ou MP3, até 30 s); vazio = sem tag"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 const auto path = params::string (a, "path");

                 if (path.isEmpty())
                 {
                     c.app.setProducerTag ({});
                     return CommandResult::success();
                 }

                 const juce::File file (path);

                 if (! juce::File::isAbsolutePath (path) || ! file.existsAsFile())
                     return CommandResult::fail ("Arquivo da tag não encontrado: "_t + path);

                 c.app.setProducerTag (file);
                 return CommandResult::success (pathResult (file));
             } });

    r.add ({ "export.producerTag", "Ver a tag do produtor"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 return CommandResult::success (pathResult (c.app.producerTag()));
             } });

    // A tag de produtor do projeto (item 31, 07/12): guardada no .wnl, com desfazer, e somada a todo MP3 exportado
    // dele (project.exportMp3), no começo e a cada N compassos. Diferente da export.setProducerTag (a do pacote).
    r.add ({ "project.setProducerTag", "Tag de produtor do projeto"_t,
             schema ({ { "on", "boolean", false, "Liga ou desliga a tag nos MP3 do projeto"_t },
                       { "path", "string", false, "Arquivo da tag (WAV ou MP3, até 30 s), caminho completo; \"\" = tira o arquivo"_t },
                       { "everyBars", "number", false, "A cada quantos compassos ela volta (1 a 64; a primeira entra no começo)"_t },
                       { "gainDb", "number", false, "Volume da tag em dB (-24 a +6)"_t } }), true,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto tag = c.model.get().producerTag;

                 if (params::has (a, "path"))
                 {
                     const auto path = params::string (a, "path");

                     if (path.isNotEmpty() && (! juce::File::isAbsolutePath (path) || path.startsWith ("\\\\") || ! juce::File (path).existsAsFile()))
                         return CommandResult::fail ("Arquivo da tag não encontrado (use o caminho completo de um WAV ou MP3 no computador): "_t + path);

                     tag.path = path;
                 }

                 tag.on = params::boolean (a, "on", params::has (a, "path") ? tag.path.isNotEmpty() : tag.on);   // escolher o arquivo já liga
                 tag.everyBars = juce::jlimit (1, 64, (int) params::number (a, "everyBars", tag.everyBars));
                 tag.gainDb = (float) juce::jlimit (-24.0, 6.0, params::number (a, "gainDb", tag.gainDb));

                 if (tag.on && tag.path.isEmpty())
                     return CommandResult::fail ("Escolha o arquivo da tag antes de ligar."_t);

                 c.model.data().producerTag = tag;
                 return CommandResult::success (producerTagResult (tag));
             } });

    r.add ({ "project.producerTag", "Ver a tag de produtor do projeto"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 return CommandResult::success (producerTagResult (c.model.get().producerTag));
             } });

    r.add ({ "export.status", "Andamento da exportação"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 return CommandResult::success (c.app.backgroundExportStatus());
             } });

    r.add ({ "export.cancel", "Cancelar a exportação"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 c.app.cancelBackgroundExport();
                 return CommandResult::success (c.app.backgroundExportStatus());
             } });

    r.add ({ "project.saveNewVersion", "Salvar nova versão"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 const auto res = c.app.saveNewVersion();
                 return fromResult (res, pathResult (c.model.file));
             } });

    r.add ({ "project.autosave", "Autosave agora", schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 const auto file = c.app.autosaveNow();
                 auto o = new juce::DynamicObject();
                 o->setProperty ("saved", file != juce::File());
                 o->setProperty ("path", file.getFullPathName());
                 return CommandResult::success (juce::var (o));
             } });
}

} // namespace whynot
