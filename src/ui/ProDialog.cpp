#include "ProDialog.h"

#include "../common/ProKey.h"
#include "../common/Text.h"

namespace whynot
{

void showProDialog (juce::Component* parent)
{
    if (! pro::locked())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "WHYNOT Pro",
                                                "A Pro está ativa para "_t + pro::activeEmail() + ".", "Ok", parent);
        return;
    }

    auto* w = new juce::AlertWindow ("WHYNOT Pro",
                                     "A Pro libera no celular: Afinação, Tom da voz, Harmonia, Dobrador, Limpa-voz, Nivelador de voz, "
                                     "EQ dinâmico, Multibanda, Comp óptico, Comp FET, EQ vintage, Console, Grave+ e a afinação nota a nota.\n\n"
                                     "Compre pelo Pix no site da WHYNOT LAB e cole aqui a chave que chega no seu e-mail."_t,
                                     juce::MessageBoxIconType::NoIcon, parent);
    w->addTextEditor ("key", {}, "Chave"_t);
    w->addButton ("Ativar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Fechar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<juce::Component> safe (parent);

    w->enterModalState (true, juce::ModalCallbackFunction::create ([w, safe] (int choice)
    {
        if (choice != 1)
            return;

        const auto email = pro::activate (w->getTextEditorContents ("key"));

        if (email.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "WHYNOT Pro",
                                                    "Pro ativada para "_t + email + ". Obrigado pelo apoio!"_t, "Ok", safe.getComponent());
        else
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "WHYNOT Pro",
                                                    "Essa chave não vale. Confira se colou a chave inteira, sem faltar nenhum pedaço."_t,
                                                    "Ok", safe.getComponent());
    }), true);
}

} // namespace whynot
