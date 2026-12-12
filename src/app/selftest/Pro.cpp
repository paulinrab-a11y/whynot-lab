// Autoteste da WHYNOT Pro (Android, 10/12/2026): a conferência da chave com um par de teste
// (tools/pro/chave_pro.py testar), a lista dos efeitos da Pro e a trava ligada à força.

#include "SelfTestKit.h"
#include "../../common/ProKey.h"
#include "../../dsp/FxCatalog.h"

namespace whynot::selftest
{

void runProSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("WHYNOT Pro (Android)");

    // par descartável: só vale para este teste, não abre o APK
    const char* testPublic =
        "ea21885cc5224fb23bd53f79a172cd349e1ec1c9767d54b1985376848072a4a8e18f7419c2961986478df773e07717fa"
        "e03fec679e09f7bce14acd5d7aa13935192e420e8fc31f05d075ccb2ffb361754cbdf9eead0882698241c3b0c762a00c"
        "7b0deb9a7d021fb65f9407d36238f94e261d0851b0e89345cead41d410cfa4c1";
    const juce::String testKey =
        "446f85267c74d289fbccbaca0b45c8d4c5c2030cbd4989d23202970b9ab0b8b36818957618953b2229f437bc18358b76"
        "115a940c50cb9fa4f91d1f51e92738cdde9114c94a5052d2e38f52642c5509c623ac5d753acfa31e60f4ea7541fb2225"
        "44427e65690662c9ab0204d8c4731828af9dc60b50f41fd428fdd8c459fa6875";

    rep.check (pro::checkKey (testKey, testPublic) == "teste@whynot.com", "chave de teste vale e devolve o e-mail");
    rep.check (pro::checkKey (" " + testKey.substring (0, 100) + "-\n" + testKey.substring (100) + " ", testPublic) == "teste@whynot.com",
               "chave colada com espaço, quebra e hífen ainda vale");
    rep.check (pro::checkKey (testKey.dropLastCharacters (1) + "0", testPublic).isEmpty(), "chave alterada não vale");
    rep.check (pro::checkKey ("zz", testPublic).isEmpty() && pro::checkKey ({}, testPublic).isEmpty(), "lixo e vazio não valem");
    rep.check (pro::checkKey (testKey).isEmpty(), "a chave de teste não abre a Pro de verdade");
    rep.check (pro::activate ("abc").isEmpty(), "ativar com chave errada recusa");

    int proCount = 0;

    for (auto* e : dsp::allEffects())
        proCount += pro::isProEffect (e->type) ? 1 : 0;

    rep.check (proCount == 13, "13 efeitos da Pro, todos no catálogo (achei " + juce::String (proCount) + ")");
    rep.check (pro::isProEffect ("tune") && ! pro::isProEffect ("eq") && ! pro::isProEffect ("reverb"), "Afinação é Pro; EQ e reverb não");

   #if ! JUCE_ANDROID
    rep.check (! pro::locked(), "no PC nada fica travado");
    pro::setLockAppliesForTest (true);
    rep.check (pro::locked(), "trava ligada à força (como no Android sem chave)");
    pro::setLockAppliesForTest (false);
    rep.check (! pro::locked(), "trava desligada de novo");
   #endif
}

} // namespace whynot::selftest
