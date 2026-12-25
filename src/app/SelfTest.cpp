// Autoteste headless: whynot-lab --self-test <relatorio.txt>. O código de saída é o número de falhas.
//
// Cada área fica num arquivo em src/app/selftest/ (um dono por arquivo, ver o quadro das sessões).
// Frente nova: crie selftest/<Área>.cpp com `void run<Área>SelfTest (SelfTestContext&)`, declare em
// selftest/SelfTestAreas.h e chame aqui, antes dos arquivos inválidos. Cada área começa com project.new e monta
// o que precisa; o que passa de uma área para outra fica nos campos do SelfTestContext.

#include "SelfTest.h"
#include "selftest/SelfTestAreas.h"

namespace whynot
{

// Frente comandos (10/11): declarada aqui para não mexer no SelfTestKit.h, que tem outro dono.
namespace selftest { void runCommandParamsSelfTest (SelfTestContext&); }   // parâmetros conferidos no registro e desfazer com foto que não abre
namespace selftest { void runUpdateSelfTest (SelfTestContext&); }          // (05/12) atualização automática, com release falsa numa pasta
namespace selftest { void runStartupSelfTest (SelfTestContext&); }         // (25/12) tempo de abrir o app por etapa (informativo)

namespace
{
    /** (23/12, leva 50c) O log do JUCE, com a hora, num arquivo ao lado do relatório. Um stopThread com prazo que mata
        uma thread escreve "!! killing thread by force !!" por aqui: a hora diz em que linha do relatório foi. A travada
        de 23/12 no ui.screenshot deixou o loader lock órfão sem dizer quem, e sem isto o dump não conta. */
    struct TimedLog final : juce::Logger
    {
        TimedLog (const juce::File& f, const selftest::Report& r) : file (f), report (r), previous (juce::Logger::getCurrentLogger())
        {
            file.replaceWithText ({});
            juce::Logger::setCurrentLogger (this);
        }

        ~TimedLog() override   { juce::Logger::setCurrentLogger (previous); }

        void logMessage (const juce::String& message) override
        {
            const juce::ScopedLock sl (lock);
            // a linha do relatório onde o autoteste está (shortcut: lido de outra thread sem trava; só um número, para achar a seção)
            file.appendText (juce::Time::getCurrentTime().formatted ("%H:%M:%S") + " [linha " + juce::String (report.lines.size()) + "] "
                                 + message + juce::newLine);
        }

        const juce::File file;
        const selftest::Report& report;
        juce::Logger* previous;
        juce::CriticalSection lock;
    };
    struct Area
    {
        const char* name;
        void (*run) (selftest::SelfTestContext&);
        bool timed;
    };

    /** As áreas da parte k de n (k a partir de 1). Com n >= 2 a última parte leva as áreas TIMED, e as outras
        dividem o resto em blocos seguidos (ver `cut`); Core e Composition (as duas primeiras) ficam na 1. */
    /** Onde começa cada bloco depois do primeiro, com 3 partes: o CI de 25/12 mediu 14,3 min nas áreas sem tempo
        julgado, e o Isolated divide em duas metades de uns 7 min (Core e Composition, refeitas na parte 2, levam 17 s). */
    const char* const cut[] = { "Isolated" };

    juce::Array<int> areasOfPart (const Area* areas, int total, int part, int parts)
    {
        juce::Array<int> plain, timed, out;
        for (int i = 0; i < total; ++i)
            (areas[i].timed ? timed : plain).add (i);

        if (parts <= 1)
        {
            for (int i = 0; i < total; ++i)
                out.add (i);
            return out;
        }
        if (part == parts)
            return timed;

        // Os blocos começam nas áreas de `cut` (escolhidas pelo tempo medido no CI); sem o número certo de cortes,
        // blocos de mesmo tamanho.
        const int blocks = parts - 1;
        juce::Array<int> starts { 0 };
        for (int j = 1; j < plain.size(); ++j)
            for (auto* c : cut)
                if (juce::String (areas[plain[j]].name) == c)
                    starts.add (j);
        if (starts.size() != blocks)
        {
            starts.clearQuick();
            for (int b = 0; b < blocks; ++b)
                starts.add (plain.size() * b / blocks);
        }
        starts.add (plain.size());

        for (int j = starts[part - 1]; j < starts[part]; ++j)
            out.add (plain[j]);
        return out;
    }
}

int runSelfTest (const juce::File& reportFile, const juce::File& workFolder, int part, int parts)
{
    using namespace selftest;

    Report rep;
    rep.file = reportFile;
    TimedLog juceLog (reportFile.withFileExtension ("log"), rep);
    HangWatch hangWatch (reportFile);   // (30/12) travou: registra a pilha e falha em vez de ficar parado
    workFolder.deleteRecursively();
    workFolder.createDirectory();

    // catálogo de plugins e registro de carga próprios do teste, sem tocar nos do usuário
    const auto dataFolder = workFolder.getChildFile ("dados");
    AppController app (true, dataFolder);
    SelfTestContext ctx { rep, app, app.getModel(), workFolder, dataFolder, {}, {} };

    runCoreSelfTest (ctx);
    runCompositionSelfTest (ctx);
    runMixingSelfTest (ctx);
    runPluginsSelfTest (ctx);
    runFinishingSelfTest (ctx);
    runSamplerSelfTest (ctx);
    runIdeasSelfTest (ctx);
    runSynthSelfTest (ctx);
    runDesignSelfTest (ctx);
    runRecordingSelfTest (ctx);
    runAutomationSelfTest (ctx);
    runPerformanceSelfTest (ctx);
    runPianoSelfTest (ctx);
    runGridSelfTest (ctx);
    runRobustnessSelfTest (ctx);
    runStretchSelfTest (ctx);
    runVoiceSelfTest (ctx);
    runSlicingSelfTest (ctx);
    runProducerSelfTest (ctx);
    runFluiditySelfTest (ctx);
    runBeatKeySelfTest (ctx);
    runLibrarySelfTest (ctx);
    runFavoritesSelfTest (ctx);
    runCommunitySelfTest (ctx);
    runProducerPianoSelfTest (ctx);
    runRenderPackSelfTest (ctx);
    runWarpCaptureSelfTest (ctx);
    runControlSelfTest (ctx);
    runAutomationRecordSelfTest (ctx);
    runPitchBendSelfTest (ctx);
    runTuneSelfTest (ctx);
    runVoicePlaylistSelfTest (ctx);
    runNoteTuneSelfTest (ctx);
    runPlaylistBlocksSelfTest (ctx);
    runSamplerBendSelfTest (ctx);
    runUxReviewSelfTest (ctx);
    runHeavyProjectSelfTest (ctx);
    runGrooveSelfTest (ctx);
    runBpmLiveSelfTest (ctx);
    runCommandParamsSelfTest (ctx);
    runWnlFuzzSelfTest (ctx);
    runAutosaveGuardSelfTest (ctx);
    runPaletteSelfTest (ctx);
    runItemChannelSelfTest (ctx);
    runScreenNoticesSelfTest (ctx);
    runTemplatesSelfTest (ctx);
    runSoundTagsSelfTest (ctx);
    runUpdateSelfTest (ctx);
    runGroupsSelfTest (ctx);
    runPluginGlideSelfTest (ctx);
    runIsolatedSelfTest (ctx);
    runStemsSelfTest (ctx);
    runProducerTagSelfTest (ctx);
    runArpeggioSelfTest (ctx);
    runMidiChannelSelfTest (ctx);
    runAutomationShapesSelfTest (ctx);
    runAutomationClipsSelfTest (ctx);
    runGuidedTourSelfTest (ctx);
    runMeterScopeSelfTest (ctx);
    runMasterLoggerSelfTest (ctx);
    runTransientSplitSelfTest (ctx);
    runChordFromNotesSelfTest (ctx);
    runExportKeepsOldSelfTest (ctx);
    runExportRangeCheckSelfTest (ctx);
    runUndoInGestureSelfTest (ctx);
    runHistoryClearGestureSelfTest (ctx);
    runScanBlockSavedSelfTest (ctx);
    runWnlDamagedArrangementSelfTest (ctx);
    runWnlClipOverflowSelfTest (ctx);
    runTempoMapRangeSelfTest (ctx);
    runStepRecordWrapSelfTest (ctx);
    runScaleSnapSharedSelfTest (ctx);
    runIsolatedWindowHideSelfTest (ctx);
    runIsolatedSlowStateSelfTest (ctx);
    runGestureOnDestroySelfTest (ctx);
    runIsolatedStateDeadlineSelfTest (ctx);
    runIsolatedReloadIdentitySelfTest (ctx);
    runRenderRangeTempoSelfTest (ctx);
    runPatternEndNotesSelfTest (ctx);
    runUndoStashOnOpenSelfTest (ctx);
    runTempoRenderBounceSelfTest (ctx);
    runWnlNewerSchemaSaveSelfTest (ctx);
    runWnlHistoryFailSelfTest (ctx);
    runAutomationRecordTempoSelfTest (ctx);
    runFreezeTempoCurveSelfTest (ctx);
    runMidiExportRampSelfTest (ctx);
    runMidiPreviewSmpteSelfTest (ctx);
    runIsolatedPingLoadSelfTest (ctx);
    runRecordTempoCurveSelfTest (ctx);
    runFxTempoCurveSelfTest (ctx);
    runIsolatedLatencyChangeSelfTest (ctx);
    runWnlUnknownValuesSelfTest (ctx);
    runFreezeSidechainSelfTest (ctx);
    runMidiGlideTempoSelfTest (ctx);
    runQuantizeHalfwaySelfTest (ctx);
    runRepeatSlideSelfTest (ctx);
    runRepeatCurvesSelfTest (ctx);
    runSingleSliceSelfTest (ctx);
    runSoloGroupSendSelfTest (ctx);
    runSamplerDecimalsSelfTest (ctx);
    runSliceRootCentsSelfTest (ctx);
    runFreezeGroupSendSelfTest (ctx);
    runSplitGainCurveSelfTest (ctx);
    runShapeOutsideSelfTest (ctx);
    runLibraryMetaCaseSelfTest (ctx);
    runCopyClipSettingsSelfTest (ctx);
    runReverseGainCurveSelfTest (ctx);
    runAutomationSpaceSelfTest (ctx);
    runBrowserFindStaleSelfTest (ctx);
    runLibraryKeySearchSelfTest (ctx);
    runMidiBendRestSelfTest (ctx);
    runExportRangeTailSelfTest (ctx);
    runOggClipWarningSelfTest (ctx);
    runExportDirectTailSelfTest (ctx);
    runPluginDuplicateStateSelfTest (ctx);
    runReportLockedSelfTest (ctx);
    runSoundCacheLockedSelfTest (ctx);
    runTakeLockedSelfTest (ctx);
    runSessionMarkerLockedSelfTest (ctx);
    runSettingsLockedSelfTest (ctx);
    runPluginMissingNoticeSelfTest (ctx);
    runQuantizeEdgeSelfTest (ctx);
    runTransposeEdgeSelfTest (ctx);
    runMixer128SelfTest (ctx);
    runTempoSplitSelfTest (ctx);
    runCleanupSelfTest (ctx);
    runChannelColourSelfTest (ctx);
    runNoteChopSelfTest (ctx);
    runPicoteSelfTest (ctx);
    runScaleSnapSelfTest (ctx);
    runTempoSelfTest (ctx);
    runCrashNoticeSelfTest (ctx);
    runNoteFlipSelfTest (ctx);
    runSimilarSoundsSelfTest (ctx);
    runArrangementsSelfTest (ctx);
    runGainReductionSelfTest (ctx);
    runStepRecordSelfTest (ctx);
    runVelocityShapeSelfTest (ctx);
    runStepTripletSelfTest (ctx);
    runAudioLoggerSelfTest (ctx);
    runPluginOnTopSelfTest (ctx);
    runAutosavePlaySelfTest (ctx);
    runLiveChordSelfTest (ctx);
    runInsertSoloSelfTest (ctx);
    runGainCurveSelfTest (ctx);
    runAudioQuantizeSelfTest (ctx);
    runMidiCompingSelfTest (ctx);
    runStepFillSelfTest (ctx);
    runNoteQuantizeSelfTest (ctx);
    runSamplerFilterSelfTest (ctx);
    runPortaGlideSelfTest (ctx);
    runFlacExportSelfTest (ctx);
    runSamplerLfoSelfTest (ctx);
    runStepShiftSelfTest (ctx);
    runSamplerLfoSyncSelfTest (ctx);
    runOggExportSelfTest (ctx);
    runStepFineSelfTest (ctx);
    runRackFilterSelfTest (ctx);
    runStepModSelfTest (ctx);
    runStepRampSelfTest (ctx);
    runStepGateSelfTest (ctx);
    runStepTransformSelfTest (ctx);
    runNoteStretchSelfTest (ctx);
    runNoteLengthsSelfTest (ctx);
    runNoteThinSelfTest (ctx);
    runChannelDuplicateSelfTest (ctx);
    runPatternDoubleSelfTest (ctx);
    runStepHumanizeSelfTest (ctx);
    runFollowRhythmSelfTest (ctx);
    runNoteShuffleSelfTest (ctx);
    runNoteTrimSelfTest (ctx);
    runCheckLoudnessSelfTest (ctx);
    runCheckMonoSelfTest (ctx);
    runCheckMixSelfTest (ctx);
    runExamplesSelfTest (ctx);
    runBeginnerTipsSelfTest (ctx);
    runPlayHintSelfTest (ctx);
    runLoadSelfTest (ctx);
    runSidechainDuckSelfTest (ctx);
    runAutoPanSelfTest (ctx);
    runVoiceChainSelfTest (ctx);
    runVocoderSelfTest (ctx);
    runMidiScaleSnapSelfTest (ctx);
    runNoteRepeatSelfTest (ctx);
    runMidiPreviewSelfTest (ctx);
    runDeclipSelfTest (ctx);
    runNotePanSelfTest (ctx);
    runNoteReleaseSelfTest (ctx);
    runDeverbSelfTest (ctx);
    runEnvFilterSelfTest (ctx);
    runNoteNamesSelfTest (ctx);
    runTimingKitSelfTest (ctx);
    runPeakControllerSelfTest (ctx);
    runPanShapeSelfTest (ctx);
    runFormulaControllerSelfTest (ctx);
    runEventEditorSelfTest (ctx);
    runZipperCheckSelfTest (ctx);
    runCpuBudgetSelfTest (ctx);
    runPatternGateSelfTest (ctx);
    runPianoKeysLitSelfTest (ctx);
    runPlayheadHeardSelfTest (ctx);
    runMixerVolumeShownSelfTest (ctx);
    runMeterTunerSelfTest (ctx);
    runAutomationCaptureSelfTest (ctx);
    runThreadStopSelfTest (ctx);
    runPlaylistGlideSelfTest (ctx);
    runFluidMixerSelfTest (ctx);
    runInsertABSelfTest (ctx);
    runTrackOrderSelfTest (ctx);
    runBeatInteiroSelfTest (ctx);
    runSettingsProjectsDiskSelfTest (ctx);
    runPluginWindowSaveSelfTest (ctx);
    runBackgroundSaveSelfTest (ctx);
    runNanGuardTrackSelfTest (ctx);
    runInvalidFilesSelfTest (ctx);
    // (24/12) a maratona roda sozinha, só pelo workflow maratona.yml: não deixa o autoteste de cada PR mais lento
    if (const auto marathon = juce::SystemStats::getEnvironmentVariable ("WHYNOT_MARATONA", {}); marathon.getDoubleValue() > 0)
    {
        runMaratonaSelfTest (ctx, marathon.getDoubleValue());
        rep.lines.add ({});
        rep.lines.add (rep.failures == 0 ? "TODOS OS TESTES PASSARAM" : juce::String (rep.failures) + " TESTE(S) FALHARAM");
        reportFile.replaceWithText (rep.lines.joinIntoString ("\n") + "\n");
        return rep.failures;
    }

    // (25/12) A lista é uma tabela para o CI dividir o autoteste em partes (--parte k/n). Área nova: uma linha
    // AREA (Nome) antes de InvalidFiles; TIMED (Nome) se ela julga tempo medido (vai para a parte só de tempo).
#define AREA(n)  Area { #n, run##n##SelfTest, false }
#define TIMED(n) Area { #n, run##n##SelfTest, true }
    static const Area areas[] = {
        AREA (Core),
        AREA (Composition),
        AREA (Mixing),
        AREA (Plugins),
        AREA (Finishing),
        AREA (Sampler),
        AREA (Ideas),
        AREA (Synth),
        AREA (Design),
        AREA (Recording),
        AREA (Automation),
        TIMED (Performance),
        AREA (Piano),
        AREA (Grid),
        AREA (Robustness),
        AREA (Stretch),
        AREA (Voice),
        AREA (Slicing),
        AREA (Producer),
        TIMED (Fluidity),
        AREA (BeatKey),
        AREA (Library),
        AREA (Favorites),
        AREA (Community),
        AREA (ProducerPiano),
        AREA (RenderPack),
        AREA (WarpCapture),
        AREA (Control),
        AREA (AutomationRecord),
        AREA (PitchBend),
        AREA (Tune),
        AREA (VoicePlaylist),
        AREA (NoteTune),
        AREA (PlaylistBlocks),
        AREA (SamplerBend),
        AREA (UxReview),
        TIMED (HeavyProject),
        AREA (Groove),
        AREA (BpmLive),
        AREA (CommandParams),
        AREA (WnlFuzz),
        AREA (AutosaveGuard),
        AREA (Palette),
        AREA (ItemChannel),
        AREA (ScreenNotices),
        AREA (Templates),
        AREA (SoundTags),
        AREA (Update),
        AREA (Groups),
        AREA (PluginGlide),
        AREA (Isolated),
        AREA (Stems),
        AREA (ProducerTag),
        AREA (Arpeggio),
        AREA (MidiChannel),
        AREA (AutomationShapes),
        AREA (AutomationClips),
        AREA (GuidedTour),
        AREA (MeterScope),
        AREA (MasterLogger),
        AREA (TransientSplit),
        AREA (ChordFromNotes),
        AREA (ExportKeepsOld),
        AREA (ExportRangeCheck),
        AREA (UndoInGesture),
        AREA (HistoryClearGesture),
        AREA (ScanBlockSaved),
        AREA (WnlDamagedArrangement),
        AREA (WnlClipOverflow),
        AREA (TempoMapRange),
        AREA (StepRecordWrap),
        AREA (ScaleSnapShared),
        AREA (IsolatedWindowHide),
        AREA (IsolatedSlowState),
        AREA (GestureOnDestroy),
        AREA (IsolatedStateDeadline),
        AREA (IsolatedReloadIdentity),
        AREA (RenderRangeTempo),
        AREA (PatternEndNotes),
        AREA (UndoStashOnOpen),
        AREA (TempoRenderBounce),
        AREA (WnlNewerSchemaSave),
        AREA (WnlHistoryFail),
        AREA (AutomationRecordTempo),
        AREA (FreezeTempoCurve),
        AREA (MidiExportRamp),
        AREA (MidiPreviewSmpte),
        AREA (IsolatedPingLoad),
        AREA (RecordTempoCurve),
        AREA (FxTempoCurve),
        AREA (IsolatedLatencyChange),
        AREA (WnlUnknownValues),
        AREA (FreezeSidechain),
        AREA (MidiGlideTempo),
        AREA (QuantizeHalfway),
        AREA (RepeatSlide),
        AREA (RepeatCurves),
        AREA (SingleSlice),
        AREA (SoloGroupSend),
        AREA (SamplerDecimals),
        AREA (SliceRootCents),
        AREA (FreezeGroupSend),
        AREA (SplitGainCurve),
        AREA (ShapeOutside),
        AREA (LibraryMetaCase),
        AREA (CopyClipSettings),
        AREA (ReverseGainCurve),
        AREA (AutomationSpace),
        AREA (BrowserFindStale),
        AREA (LibraryKeySearch),
        AREA (MidiBendRest),
        AREA (ExportRangeTail),
        AREA (OggClipWarning),
        AREA (ExportDirectTail),
        AREA (PluginDuplicateState),
        AREA (ReportLocked),
        AREA (SoundCacheLocked),
        AREA (TakeLocked),
        AREA (SessionMarkerLocked),
        AREA (SettingsLocked),
        AREA (PluginMissingNotice),
        AREA (QuantizeEdge),
        AREA (TransposeEdge),
        TIMED (Mixer128),
        AREA (TempoSplit),
        AREA (Cleanup),
        AREA (ChannelColour),
        AREA (NoteChop),
        AREA (Picote),
        AREA (ScaleSnap),
        AREA (Tempo),
        AREA (CrashNotice),
        AREA (NoteFlip),
        AREA (SimilarSounds),
        AREA (Arrangements),
        AREA (GainReduction),
        AREA (StepRecord),
        AREA (VelocityShape),
        AREA (StepTriplet),
        AREA (AudioLogger),
        AREA (PluginOnTop),
        AREA (AutosavePlay),
        AREA (LiveChord),
        AREA (InsertSolo),
        AREA (GainCurve),
        AREA (AudioQuantize),
        AREA (MidiComping),
        AREA (StepFill),
        AREA (NoteQuantize),
        AREA (SamplerFilter),
        AREA (PortaGlide),
        AREA (FlacExport),
        AREA (SamplerLfo),
        AREA (StepShift),
        AREA (SamplerLfoSync),
        AREA (OggExport),
        AREA (StepFine),
        AREA (RackFilter),
        AREA (StepMod),
        AREA (StepRamp),
        AREA (StepGate),
        AREA (StepTransform),
        AREA (NoteStretch),
        AREA (NoteLengths),
        AREA (NoteThin),
        AREA (ChannelDuplicate),
        AREA (PatternDouble),
        AREA (StepHumanize),
        AREA (FollowRhythm),
        AREA (NoteShuffle),
        AREA (NoteTrim),
        AREA (CheckLoudness),
        AREA (CheckMono),
        AREA (CheckMix),
        AREA (Examples),
        AREA (BeginnerTips),
        AREA (PlayHint),
        AREA (Load),
        AREA (SidechainDuck),
        AREA (AutoPan),
        AREA (VoiceChain),
        AREA (Vocoder),
        AREA (MidiScaleSnap),
        AREA (NoteRepeat),
        AREA (MidiPreview),
        AREA (Declip),
        AREA (NotePan),
        AREA (NoteRelease),
        AREA (Deverb),
        AREA (EnvFilter),
        AREA (NoteNames),
        AREA (TimingKit),
        AREA (PeakController),
        AREA (PanShape),
        AREA (FormulaController),
        AREA (EventEditor),
        AREA (ZipperCheck),
        TIMED (CpuBudget),
        AREA (PatternGate),
        AREA (PianoKeysLit),
        AREA (PlayheadHeard),
        AREA (MixerVolumeShown),
        AREA (MeterTuner),
        AREA (AutomationCapture),
        AREA (ThreadStop),
        TIMED (AudioOffUi),
        TIMED (KitOffUi),
        TIMED (SoundOffUi),
        TIMED (FluidMixer),
        AREA (InsertAB),
        AREA (TrackOrder),
        AREA (BeatInteiro),
        AREA (SettingsProjectsDisk),
        AREA (PluginWindowSave),
        TIMED (BackgroundSave),
        AREA (NanGuardTrack),
        TIMED (Startup),
        AREA (DesfazerEdit),
        AREA (SynthFxOnDemand),
        AREA (InvalidFiles),
    };
#undef AREA
#undef TIMED

    const int total = (int) std::size (areas);
    const auto chosen = areasOfPart (areas, total, part, parts);

    if (parts <= 1)
    {
        for (auto& a : areas)
            a.run (ctx);
    }
    else
    {
        // Core e Composition deixam o beat e o projeto de demonstração no ctx, e Plugins deixa os plugins de teste
        // no catálogo (o Isolated e o abrir fora da tela usam): a parte sem elas roda as três antes, num relatório à
        // parte (as checagens delas contam só na parte que as tem). Uns 31 s no CI.
        if (! chosen.contains (0))
        {
            Report prepRep;
            SelfTestContext prep { prepRep, app, app.getModel(), workFolder, dataFolder, {}, {} };
            runCoreSelfTest (prep);
            runCompositionSelfTest (prep);
            runPluginsSelfTest (prep);
            ctx.beatWav = prep.beatWav;
            ctx.demoProject = prep.demoProject;
            if (prepRep.failures > 0)
                rep.check (false, "preparo da parte (Core, Composition e Plugins): "_t + juce::String (prepRep.failures) + " falha(s)");
        }

        for (int i : chosen)
        {
            const int before = rep.lines.size();
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            areas[i].run (ctx);
            int checks = 0;
            for (int l = before; l < rep.lines.size(); ++l)
                if (rep.lines[l].startsWith ("  ok: ") || rep.lines[l].startsWith ("  FALHOU: "))
                    ++checks;
            // o job que soma as partes (tools/ci/somar-partes.ps1) lê esta linha
            rep.lines.add ("## area " + juce::String (i + 1) + "/" + juce::String (total) + " " + areas[i].name + ": "
                           + juce::String (checks) + " checagens em " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms");
            rep.flush();
        }
    }

    rep.lines.add ({});
    rep.lines.add (rep.failures == 0 ? "TODOS OS TESTES PASSARAM" : juce::String (rep.failures) + " TESTE(S) FALHARAM");
    reportFile.replaceWithText (rep.lines.joinIntoString ("\n") + "\n");
    return rep.failures;
}

} // namespace whynot
