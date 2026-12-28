#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QTemporaryDir>

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {
void appendU16(QByteArray &bytes, uint16_t value)
{
    bytes.append(static_cast<char>(value & 0xffu));
    bytes.append(static_cast<char>((value >> 8) & 0xffu));
}

void appendU32(QByteArray &bytes, uint32_t value)
{
    bytes.append(static_cast<char>(value & 0xffu));
    bytes.append(static_cast<char>((value >> 8) & 0xffu));
    bytes.append(static_cast<char>((value >> 16) & 0xffu));
    bytes.append(static_cast<char>((value >> 24) & 0xffu));
}

bool createWave(const QString &path)
{
    constexpr uint32_t sampleRate = 44100;
    constexpr uint32_t frames = 22050;
    constexpr uint32_t channels = 2;
    constexpr uint32_t dataBytes = frames * channels * 2;
    QByteArray wave;
    wave.reserve(static_cast<qsizetype>(44 + dataBytes));
    wave.append("RIFF", 4);
    appendU32(wave, 36u + dataBytes);
    wave.append("WAVEfmt ", 8);
    appendU32(wave, 16);
    appendU16(wave, 1);
    appendU16(wave, static_cast<uint16_t>(channels));
    appendU32(wave, sampleRate);
    appendU32(wave, sampleRate * channels * 2);
    appendU16(wave, static_cast<uint16_t>(channels * 2));
    appendU16(wave, 16);
    wave.append("data", 4);
    appendU32(wave, dataBytes);
    constexpr double pi = 3.14159265358979323846;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        const double phase = 2.0 * pi * 440.0 * static_cast<double>(frame) / sampleRate;
        const int16_t sample = static_cast<int16_t>(std::lround(std::sin(phase) * 9000.0));
        const uint16_t bits = static_cast<uint16_t>(sample);
        appendU16(wave, bits);
        appendU16(wave, bits);
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const bool written = file.write(wave) == wave.size();
    file.close();
    return written;
}

int fail(const char *message, const QByteArray &details = {})
{
    std::fprintf(stderr, "FAIL: %s\n", message);
    if (!details.isEmpty())
        std::fprintf(stderr, "%s\n", details.constData());
    return 1;
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QString skinPath;
    QString dspPluginPath;
    QString dspModuleIndex = QStringLiteral("0");    QString visPluginPath;
    QString visModuleIndex = QStringLiteral("0");
    for (int i = 2; i < argc; ++i) {
        const QString option = QString::fromLocal8Bit(argv[i]);
        if (option == QStringLiteral("--skin") && i + 1 < argc)
            skinPath = QString::fromLocal8Bit(argv[++i]);
        else if (option == QStringLiteral("--dsp-plugin") && i + 1 < argc)
            dspPluginPath = QString::fromLocal8Bit(argv[++i]);
        else if (option == QStringLiteral("--dsp-module") && i + 1 < argc)
            dspModuleIndex = QString::fromLocal8Bit(argv[++i]);
        else if (option == QStringLiteral("--vis-plugin") && i + 1 < argc)
            visPluginPath = QString::fromLocal8Bit(argv[++i]);
        else if (option == QStringLiteral("--vis-module") && i + 1 < argc)
            visModuleIndex = QString::fromLocal8Bit(argv[++i]);
        else
            return fail("Unknown or incomplete native player smoke option");
    }
    QTemporaryDir temporary;
    if (!temporary.isValid())
        return fail("Could not create an isolated native-player test directory");
    const QString home = temporary.filePath(QStringLiteral("home"));
    const QString config = temporary.filePath(QStringLiteral("config"));
    if (!QDir().mkpath(home) || !QDir().mkpath(config))
        return fail("Could not create isolated preferences directories");
    const QString wavePath = temporary.filePath(QStringLiteral("native-player-smoke.wav"));
    if (!createWave(wavePath))
        return fail("Could not create the WAV fixture");
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("HOME"), home);
    environment.insert(QStringLiteral("XDG_CONFIG_HOME"), config);
    environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    environment.insert(QStringLiteral("QT_QUICK_BACKEND"), QStringLiteral("software"));
    environment.insert(QStringLiteral("SDL_AUDIO_DRIVER"), QStringLiteral("dummy"));
    environment.insert(QStringLiteral("WINAMP_PLUGIN_DIR"), QFileInfo(QString::fromLocal8Bit(argv[1])).absolutePath());
    environment.remove(QStringLiteral("WINAMP_SKIN"));
    QProcess player;
    player.setProcessEnvironment(environment);
    player.setProcessChannelMode(QProcess::MergedChannels);
    QStringList arguments{QStringLiteral("--self-test")};
    if (!skinPath.isEmpty())
        arguments << QStringLiteral("--skin") << skinPath;
    if (!dspPluginPath.isEmpty())
        arguments << QStringLiteral("--dsp-plugin") << dspPluginPath << QStringLiteral("--dsp-module") << dspModuleIndex;
    if (!visPluginPath.isEmpty())
        arguments << QStringLiteral("--vis-plugin") << visPluginPath << QStringLiteral("--vis-module") << visModuleIndex;
    arguments << wavePath;
    player.start(QString::fromLocal8Bit(argv[1]), arguments);
    if (!player.waitForStarted(10000))
        return fail("Native Winamp player did not start", player.readAll());
    if (!player.waitForFinished(20000)) {
        player.kill();
        player.waitForFinished(5000);
        return fail("Native Winamp player did not reach EOF within 20 seconds", player.readAll());
    }
    const QByteArray output = player.readAll();
    if (player.exitStatus() != QProcess::NormalExit || player.exitCode() != 0)
        return fail("Native Winamp player failed its headless playback/visualization test", output);
    std::puts(!visPluginPath.isEmpty()
        ? "Native Winamp VIS plugin playback and Render test passed."
        : (!dspPluginPath.isEmpty()
        ? "Native Winamp DSP plugin playback, FFT and VU test passed."
            : (!skinPath.isEmpty()
                ? "Native Winamp Modern skin, input/output plugins, playback, FFT and VU test passed."
                : "Native Winamp classic skin, input/output plugins, playback, FFT and VU test passed.")));
    return 0;
}
