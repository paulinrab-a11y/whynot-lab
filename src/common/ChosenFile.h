#pragma once

#include <JuceHeader.h>

namespace whynot
{

#if JUCE_ANDROID
namespace chosen
{
    inline juce::File importFolder()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("WHYNOT LAB").getChildFile ("Importados");
    }

    /** O arquivo local por trás da URL, só se ele é do próprio app. O JUCE traduz content:// em caminho
        sempre que dá, mas o Android não deixa ler pelo caminho o que outro app criou (Downloads, Drive). */
    inline juce::File ownLocalFile (const juce::URL& url)
    {
        if (! url.isLocalFile())
            return {};

        const auto file = url.getLocalFile();
        const auto root = importFolder().getParentDirectory();
        return file == root || file.isAChildOf (root) ? file : juce::File();
    }

    inline juce::String legalName (const juce::AndroidDocument& doc, const char* fallback)
    {
        const auto name = doc.getInfo().getName();
        return juce::File::createLegalFileName (name.isNotEmpty() ? name : juce::String (fallback));
    }

    /** Copia um documento content:// para target. Cópia pela metade não fica para trás. */
    inline bool copyDocument (const juce::AndroidDocument& doc, const juce::File& target)
    {
        auto in = doc.createInputStream();

        if (in == nullptr)
            return false;

        {
            juce::FileOutputStream out (target);

            if (out.openedOk() && out.writeFromInputStream (*in, -1) >= 0 && out.getStatus().wasOk())
            {
                out.flush();
                return true;
            }
        }

        target.deleteFile();
        return false;
    }

    /** Os filhos de uma pasta content://. O makeNonRecursive do JUCE 8.0.13 lista pelo caminho local,
        e o Android esconde esse caminho para pastas de outros apps (vem vazio); aqui a lista vem do
        DocumentsContract, com a permissão da árvore que o usuário deu no seletor. */
    inline juce::Array<juce::AndroidDocument> children (const juce::AndroidDocument& dir)
    {
        juce::Array<juce::AndroidDocument> result;
        auto* env = juce::getEnv();

        if (env == nullptr)
            return result;

        const auto failed = [env]
        {
            if (! env->ExceptionCheck())
                return false;

            env->ExceptionClear();
            return true;
        };

        const juce::LocalRef<jclass> uriClass (env->FindClass ("android/net/Uri"));
        const juce::LocalRef<jclass> contract (env->FindClass ("android/provider/DocumentsContract"));

        if (failed() || uriClass == nullptr || contract == nullptr)
            return result;

        const auto parse         = env->GetStaticMethodID (uriClass, "parse", "(Ljava/lang/String;)Landroid/net/Uri;");
        const auto uriToString   = env->GetMethodID (uriClass, "toString", "()Ljava/lang/String;");
        const auto getDocumentId = env->GetStaticMethodID (contract, "getDocumentId", "(Landroid/net/Uri;)Ljava/lang/String;");
        const auto childrenOf    = env->GetStaticMethodID (contract, "buildChildDocumentsUriUsingTree",
                                                           "(Landroid/net/Uri;Ljava/lang/String;)Landroid/net/Uri;");
        const auto documentOf    = env->GetStaticMethodID (contract, "buildDocumentUriUsingTree",
                                                           "(Landroid/net/Uri;Ljava/lang/String;)Landroid/net/Uri;");

        if (failed())
            return result;

        const juce::LocalRef<jobject> dirUri (env->CallStaticObjectMethod (uriClass, parse, juce::javaString (dir.getUrl().toString (false)).get()));
        const juce::LocalRef<jobject> dirId (env->CallStaticObjectMethod (contract, getDocumentId, dirUri.get()));

        if (failed() || dirId == nullptr)
            return result;

        const juce::LocalRef<jobject> listUri (env->CallStaticObjectMethod (contract, childrenOf, dirUri.get(), dirId.get()));

        const auto context = juce::getAppContext();
        const juce::LocalRef<jclass> contextClass (env->GetObjectClass (context.get()));
        const juce::LocalRef<jobject> resolver (env->CallObjectMethod (context.get(),
            env->GetMethodID (contextClass, "getContentResolver", "()Landroid/content/ContentResolver;")));

        if (failed() || resolver == nullptr)
            return result;

        const juce::LocalRef<jclass> resolverClass (env->GetObjectClass (resolver.get()));
        const auto query = env->GetMethodID (resolverClass, "query",
            "(Landroid/net/Uri;[Ljava/lang/String;Ljava/lang/String;[Ljava/lang/String;Ljava/lang/String;)Landroid/database/Cursor;");

        const juce::LocalRef<jclass> stringClass (env->FindClass ("java/lang/String"));
        const juce::LocalRef<jobjectArray> columns (env->NewObjectArray (1, stringClass, juce::javaString ("document_id").get()));
        const juce::LocalRef<jobject> cursor (env->CallObjectMethod (resolver.get(), query, listUri.get(), columns.get(), nullptr, nullptr, nullptr));

        if (failed() || cursor == nullptr)
            return result;

        const juce::LocalRef<jclass> cursorClass (env->GetObjectClass (cursor.get()));
        const auto moveToNext = env->GetMethodID (cursorClass, "moveToNext", "()Z");
        const auto getString  = env->GetMethodID (cursorClass, "getString", "(I)Ljava/lang/String;");

        while (env->CallBooleanMethod (cursor.get(), moveToNext) && ! failed())
        {
            const juce::LocalRef<jstring> id ((jstring) env->CallObjectMethod (cursor.get(), getString, 0));
            const juce::LocalRef<jobject> childUri (env->CallStaticObjectMethod (contract, documentOf, dirUri.get(), id.get()));
            const juce::LocalRef<jstring> text ((jstring) env->CallObjectMethod (childUri.get(), uriToString));

            if (failed() || text == nullptr)
                break;

            const auto child = juce::AndroidDocument::fromDocument (juce::URL (juce::juceString (env, text.get())));

            if (child.hasValue())
                result.add (child);
        }

        env->CallVoidMethod (cursor.get(), env->GetMethodID (cursorClass, "close", "()V"));
        failed();
        return result;
    }

    /** Copia a árvore inteira, com as subpastas (o samples/ de um projeto continua ao lado do .wnl). */
    inline void copyTree (const juce::AndroidDocument& dir, const juce::File& target)
    {
        target.createDirectory();

        for (const auto& child : children (dir))
        {
            const auto dest = target.getChildFile (legalName (child, "item"));

            if (child.getInfo().isDirectory())
                copyTree (child, dest);
            else
                copyDocument (child, dest);
        }
    }
}
#endif

/** O que o seletor de arquivos devolveu, como arquivo comum.

    No PC é o próprio arquivo. No Android o seletor do sistema devolve content://. Arquivo da pasta do app
    (Documents/WHYNOT LAB) é usado no lugar; o resto (Downloads, Drive, WhatsApp) é copiado para
    WHYNOT LAB/Importados, e o app lê um arquivo comum. Pasta (árvore) não vira arquivo: para ela, chosenFolder. */
inline juce::Array<juce::File> chosenFiles (const juce::FileChooser& fc)
{
   #if JUCE_ANDROID
    juce::Array<juce::File> files;

    for (const auto& url : fc.getURLResults())
    {
        if (const auto own = chosen::ownLocalFile (url); own != juce::File())
        {
            files.add (own);
            continue;
        }

        const auto doc = juce::AndroidDocument::fromDocument (url);

        if (! doc.hasValue() || doc.getInfo().isDirectory())
            continue;

        chosen::importFolder().createDirectory();
        auto target = chosen::importFolder().getChildFile (chosen::legalName (doc, "importado"));

        if (target.exists())
            target = target.getNonexistentSibling();   // o mesmo nome de outra origem não apaga a cópia anterior

        if (chosen::copyDocument (doc, target))
            files.add (target);
    }

    return files;
   #else
    return fc.getResults();
   #endif
}

inline juce::File chosenFile (const juce::FileChooser& fc)
{
    const auto files = chosenFiles (fc);
    return files.isEmpty() ? juce::File() : files.getFirst();
}

/** A pasta que o seletor devolveu (canSelectDirectories), como pasta comum.

    No Android a pasta vem como árvore content://: ela é copiada inteira para WHYNOT LAB/Importados/<nome>.
    shortcut: copia tudo, mesmo uma pasta enorme; se pesar, ler a árvore direto em vez de copiar. */
inline juce::File chosenFolder (const juce::FileChooser& fc)
{
   #if JUCE_ANDROID
    const auto urls = fc.getURLResults();

    if (urls.isEmpty())
        return {};

    if (const auto own = chosen::ownLocalFile (urls.getFirst()); own != juce::File())
        return own;

    const auto tree = juce::AndroidDocument::fromTree (urls.getFirst());

    if (! tree.hasValue())
        return {};

    auto target = chosen::importFolder().getChildFile (chosen::legalName (tree, "pasta"));

    if (target.exists())
        target = target.getNonexistentSibling (false);

    chosen::copyTree (tree, target);
    return target;
   #else
    return fc.getResult();
   #endif
}

} // namespace whynot
