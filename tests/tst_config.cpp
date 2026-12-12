/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include "Config.h"
#include "Paths.h"
#include "TestUtil.h"

#include <QFile>
#include <QtTest>

#include <sys/stat.h>

static int modeOf(const QString &path)
{
    struct stat st;
    if (::stat(QFile::encodeName(path).constData(), &st) != 0)
        return -1;
    return int(st.st_mode & 0777);
}

class TestConfig : public QObject
{
    Q_OBJECT
private slots:
    void defaultsAreWritten()
    {
        TempHome home;
        QVERIFY(!QFile::exists(Paths::configFile()));
        const Config c = Config::load();
        QVERIFY(QFile::exists(Paths::configFile()));
        QCOMPARE(c.provider, QStringLiteral("anthropic"));
        QCOMPARE(c.anthropic.model, QStringLiteral("claude-opus-5-5"));
        QCOMPARE(c.anthropic.apiVersion, QStringLiteral("2026-10-21"));
        QCOMPARE(c.anthropic.effort, QStringLiteral("low"));
        QVERIFY(c.anthropic.fallbacks);
        QCOMPARE(c.language, QStringLiteral("auto"));
        QVERIFY(Config::setValue("main/provider", "chatgpt"));
        QVERIFY(Config::setValue("main/countdown_ms", 3000));
        QCOMPARE(Config::load().provider, QStringLiteral("chatgpt"));
        QCOMPARE(Config::load().countdownMs, 3000);
        QCOMPARE(c.confirm, QStringLiteral("countdown"));
        QCOMPARE(c.countdownMs, 2000);
        QCOMPARE(c.stt.model, QStringLiteral("gpt-transcribe"));
        QCOMPARE(c.stt.url(), QStringLiteral("https://api.openai.com/v1/audio/transcriptions"));
        QCOMPARE(modeOf(Paths::configDir()), 0700);
        QVERIFY(!c.stt.usable());
    }

    void secretsMergeAndMode()
    {
        TempHome home;
        Config::load();
        QString err;
        QVERIFY(Config::saveSecrets({{"anthropic_key", "sk-ant-aaaaaaaa"}}, &err));
        QVERIFY(Config::saveSecrets({{"openai_key", "sk-openai-bbbbbbbb"}}, &err));
        QCOMPARE(modeOf(Paths::secretsFile()), 0600);
        Config c = Config::load();
        QCOMPARE(c.secrets.anthropicKey, QStringLiteral("sk-ant-aaaaaaaa"));
        QCOMPARE(c.secrets.openaiKey, QStringLiteral("sk-openai-bbbbbbbb"));
        QCOMPARE(c.anthropic.key, c.secrets.anthropicKey);
        // STT at api.openai.com uses the OpenAI key.
        QVERIFY(c.stt.usable());
        QCOMPARE(c.stt.key, c.secrets.openaiKey);
        QVERIFY(Config::saveSecrets({{"anthropic_key", "-"}}, &err));
        QVERIFY(Config::load().secrets.anthropicKey.isEmpty());
    }

    void loosePermissionsAreRefused()
    {
        TempHome home;
        Config::load();
        QFile f(Paths::secretsFile());
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("[keys]\nanthropic_key=sk-ant-cccccccc\n");
        f.close();
        ::chmod(QFile::encodeName(Paths::secretsFile()).constData(), 0644);
        const Config c = Config::load();
        QCOMPARE(c.secretsError, QStringLiteral("permissions too open"));
        QVERIFY(c.secrets.anthropicKey.isEmpty());
        // Saving rewrites the file with mode 0600.
        QString err;
        QVERIFY(Config::saveSecrets({{"openai_key", "sk-dddddddd"}}, &err));
        QCOMPARE(modeOf(Paths::secretsFile()), 0600);
        QVERIFY(Config::load().secretsError.isEmpty());
    }

    void selfHostedSttNeedsNoKey()
    {
        TempHome home;
        Config::load();

        QVERIFY(Config::setValue("stt/base_url", "http://192.168.1.10:8000/v1/"));
        QVERIFY(Config::setValue("stt/model", "whisper-1"));
        QVERIFY(Config::setValue("main/language", "de"));
        const Config c = Config::load();
        QVERIFY(c.stt.usable());
        QVERIFY(c.stt.key.isEmpty());
        QCOMPARE(c.stt.url(), QStringLiteral("http://192.168.1.10:8000/v1/audio/transcriptions"));
        QCOMPARE(c.stt.language, QStringLiteral("de"));
    }

    void commaValuesAndUnknownKeys()
    {
        TempHome home;
        Config::load();
        QFile f(Paths::configFile());
        QVERIFY(f.open(QIODevice::Append));
        f.write("\n[stt]\nprompt=AsteroidOS, hoki, Yocto\nkeywords=bitbake, Qt\n[whatever]\nfoo=bar\n");
        f.close();
        const Config c = Config::load();
        QCOMPARE(c.stt.prompt, QStringLiteral("AsteroidOS, hoki, Yocto"));
        QCOMPARE(c.stt.keywords, (QStringList{"bitbake", "Qt"}));
    }

    void systemPromptFile()
    {
        TempHome home;
        Config c = Config::load();
        QVERIFY(c.systemPrompt().contains("smartwatch"));
        QFile f(home.dir.path() + "/prompt.txt");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("Custom prompt\n");
        f.close();
        Config::setValue("main/system_prompt_file", f.fileName());
        QCOMPARE(Config::load().systemPrompt(), QStringLiteral("Custom prompt"));
    }
};

QTEST_GUILESS_MAIN(TestConfig)
#include "tst_config.moc"
