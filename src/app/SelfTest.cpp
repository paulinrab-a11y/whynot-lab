// Autoteste headless: whynot-lab --self-test <relatorio.txt>. O código de saída é o número de falhas.
//
// Cada área fica num arquivo em src/app/selftest/ (um dono por arquivo, ver o quadro das sessões).
// Frente nova: crie selftest/<Área>.cpp com `void run<Área>SelfTest (SelfTestContext&)`, declare em
// SelfTestKit.h e chame aqui, antes dos arquivos inválidos. Cada área começa com project.new e monta
// o que precisa; o que passa de uma área para outra fica nos campos do SelfTestContext.

#include "SelfTest.h"
#include "selftest/SelfTestKit.h"

namespace whynot
{

// Frente comandos (10/11): declarada aqui para não mexer no SelfTestKit.h, que tem outro dono.
namespace selftest { void runCommandParamsSelfTest (SelfTestContext&); }   // parâmetros conferidos no registro e desfazer com foto que não abre
namespace selftest { void runUpdateSelfTest (SelfTestContext&); }          // (05/12) atualização automática, com release falsa numa pasta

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
}

int runSelfTest (const juce::File& reportFile, const juce::File& workFolder)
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

    // (24/12) a maratona roda sozinha, só pelo workflow maratona.yml: não deixa o autoteste de cada PR mais lento
    if (const auto marathon = juce::SystemStats::getEnvironmentVariable ("WHYNOT_MARATONA", {}); marathon.getDoubleValue() > 0)
    {
        runMaratonaSelfTest (ctx, marathon.getDoubleValue());
        rep.lines.add ({});
        rep.lines.add (rep.failures == 0 ? "TODOS OS TESTES PASSARAM" : juce::String (rep.failures) + " TESTE(S) FALHARAM");
        reportFile.replaceWithText (rep.lines.joinIntoString ("\n") + "\n");
        return rep.failures;
    }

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
    runAudioOffUiSelfTest (ctx);
    runKitOffUiSelfTest (ctx);
    runSoundOffUiSelfTest (ctx);
    runFluidMixerSelfTest (ctx);
    runInsertABSelfTest (ctx);
    runTrackOrderSelfTest (ctx);
    runBeatInteiroSelfTest (ctx);
    runSettingsProjectsDiskSelfTest (ctx);
    runPluginWindowSaveSelfTest (ctx);
    runBackgroundSaveSelfTest (ctx);
    runNanGuardTrackSelfTest (ctx);
    runInvalidFilesSelfTest (ctx);

    rep.lines.add ({});
    rep.lines.add (rep.failures == 0 ? "TODOS OS TESTES PASSARAM" : juce::String (rep.failures) + " TESTE(S) FALHARAM");
    reportFile.replaceWithText (rep.lines.joinIntoString ("\n") + "\n");
    return rep.failures;
}

} // namespace whynot
