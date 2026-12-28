#include "test_system.h"

void TestSystem::testNoMultimediaBackendDegradesHonestly() {
        qputenv("SEN_NO_MULTIMEDIA", "1");
        QVERIFY(!Sen::Core::Platform::MultimediaSupport::available());
        QVERIFY(!Sen::Core::Platform::MultimediaSupport::unavailableReason().isEmpty());
        {
            ZaloClient client;
            QVERIFY(!client.multimediaAvailable());
            QSignalSpy notices(&client, &ZaloClient::notice);
            client.toggleVoice(QStringLiteral("m-fixture"), QStringLiteral("https://example.invalid/voice.m4a"));
            QCOMPARE(notices.count(), 1);
            client.voiceRecorder()->refreshAvailability();
            QCOMPARE(client.voiceRecorder()->unavailableReason(), QStringLiteral("no_multimedia"));
            QVERIFY(!Sen::Core::Call::CameraSender::cameraAvailable());
            QVERIFY(client.calls()->cameraDevices().isEmpty());
            QVERIFY(client.calls()->audioInputDevices().isEmpty());
        }
        qunsetenv("SEN_NO_MULTIMEDIA");
    }

void TestSystem::testSoundPreviewLifecycle() {
        ZaloClient client;

        QSignalSpy previewSpy(&client, &ZaloClient::previewPlayingChanged);
        client.playSoundPreview("notification", "pop");
        QCOMPARE(client.isPreviewPlaying(), true);
        QCOMPARE(client.currentPreviewSound(), QString("pop"));
        QCOMPARE(previewSpy.count(), 1);

        client.playSoundPreview("ringtone", "classic");
        QCOMPARE(client.isPreviewPlaying(), true);
        QCOMPARE(client.currentPreviewSound(), QString("classic"));

        for (const QString& key : Sen::Core::Platform::SoundEngine::notificationKeys()
                                  + Sen::Core::Platform::SoundEngine::ringtoneKeys()) {
            const QString path = Sen::Core::Platform::SoundEngine::renderToFile(key);
            QVERIFY2(!path.isEmpty(), qPrintable(key));
            QFile wav(path);
            QVERIFY(wav.open(QIODevice::ReadOnly));
            QVERIFY(wav.read(4) == "RIFF");
            QVERIFY(wav.size() > 1000);
        }

        client.stopSoundPreview();
        QCOMPARE(client.isPreviewPlaying(), false);
        QCOMPARE(client.currentPreviewSound(), QString(""));
        QVERIFY(previewSpy.count() >= 3);
    }

void TestSystem::testSoundEngineIsLazy() {
        SoundEngine engine;
        QVERIFY(engine.findChild<QSoundEffect*>() == nullptr);
        QVERIFY(!engine.isPlaying());
        engine.stop();
        engine.play("notification", "pop");
        QVERIFY(engine.findChild<QSoundEffect*>() != nullptr);
        engine.stop();
    }

void TestSystem::testIncomingCallWorkflow() {
        ZaloClient client;
        QSignalSpy callSpy(&client, &ZaloClient::incomingCallStateChanged);

        client.triggerSimulatedIncomingCall("Trần Thị B");
        QCOMPARE(callSpy.count(), 1);

        client.answerCall();
        QCOMPARE(callSpy.count(), 2);
    }

void TestSystem::testCallEngineLifecycleAndCrypto() {
        ZCallEngine engine;
        QCOMPARE(engine.callState(), CallState::Idle);

        QByteArray zrtpSecret = "MY-ZRTP-SECRET";
        QByteArray salt = "SALT-16BYTES1234";
        QByteArray srtpKey = ZCallEngine::deriveSrtpMasterKey(zrtpSecret, salt);
        QCOMPARE(srtpKey.size(), 16);

        engine.startCall("peer-uid-1", "Võ Thị Sáu", false);
        QCOMPARE(engine.callState(), CallState::CallingOutgoing);
        QCOMPARE(engine.currentCaller(), QString("Võ Thị Sáu"));

        engine.setMutedMic(true);
        QCOMPARE(engine.isMutedMic(), true);
        engine.setMutedSpeaker(true);
        QCOMPARE(engine.isMutedSpeaker(), true);
        engine.startScreenShare();
        QCOMPARE(engine.isScreenSharing(), true);
        engine.stopScreenShare();
        QCOMPARE(engine.isScreenSharing(), false);

        engine.endCall();
        QCOMPARE(engine.callState(), CallState::Ended);

        QVector<AudioDevice> inputs = engine.getAudioDevices(true);
        QVERIFY(!inputs.isEmpty());
        QVector<AudioDevice> outputs = engine.getAudioDevices(false);
        QVERIFY(!outputs.isEmpty());
    }

void TestSystem::testMediaUtilsThumbnails() {
        QImage testImg(100, 100, QImage::Format_RGB32);
        testImg.fill(Qt::blue);
        QByteArray buffer;
        QBuffer qbuf(&buffer);
        qbuf.open(QIODevice::WriteOnly);
        testImg.save(&qbuf, "PNG");

        QByteArray thumbBytes = MediaUtils::generateThumbnailBuffer(buffer, 48, 48);
        QVERIFY(!thumbBytes.isEmpty());

        QString tmpIn = "/tmp/test_thumb_in.png";
        QString tmpOut = "/tmp/test_thumb_out.jpg";
        testImg.save(tmpIn);
        bool ok = MediaUtils::generateThumbnailFs(tmpIn, tmpOut, 48, 48);
        QVERIFY(ok);
        QVERIFY(QFile::exists(tmpOut));
        QFile::remove(tmpIn);
        QFile::remove(tmpOut);

        bool jxl = MediaUtils::isJxlSupported();
        Q_UNUSED(jxl);

        QVERIFY(MediaUtils::isIrCamera("Integrated IR Camera"));
        QVERIFY(MediaUtils::isIrCamera("Windows Hello Infrared Sensor"));
        QVERIFY(!MediaUtils::isIrCamera("HD Web Camera 1080p"));
    }

void TestSystem::testMediaImageProviderScalesLocalFile() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString file = tmp.filePath("photo.png");
        QImage src(800, 400, QImage::Format_RGB32);
        src.fill(Qt::darkCyan);
        QVERIFY(src.save(file));

        AvatarImageProvider provider(false);
        QQuickImageResponse* response = provider.requestImageResponse(QUrl::fromLocalFile(file).toString(), QSize(320, 0));
        QVERIFY(response);
        QSignalSpy finished(response, &QQuickImageResponse::finished);
        QVERIFY(finished.wait(5000));
        QQuickTextureFactory* factory = response->textureFactory();
        QVERIFY(factory);
        const QImage out = factory->image();
        QCOMPARE(out.width(), 320);
        QCOMPARE(out.height(), 160);
        delete factory;
        delete response;
    }

void TestSystem::testMediaImageProviderReportsFailureReason() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        AvatarImageProvider provider(false);
        QQuickImageResponse* response = provider.requestImageResponse(
            QUrl::fromLocalFile(tmp.filePath("missing.png")).toString(), QSize(320, 0));
        QVERIFY(response);
        QSignalSpy finished(response, &QQuickImageResponse::finished);
        QVERIFY(finished.wait(5000));
        QVERIFY(response->errorString().startsWith("cannot read"));
        delete response;
    }

void TestSystem::testPeerVideoDecodeToSink() {
        using namespace Sen::Core::Call;
        if (!CallBridge::videoSupported())
            QSKIP(qPrintable("OpenH264 unavailable: " + OpenH264::instance().unavailableReason()));
        qInfo() << "OpenH264" << OpenH264::instance().version();

        const QSize size(320, 240);
        H264Encoder encoder;
        QVERIFY(encoder.open(size, 15, 400000));
        QList<QPair<bool, QByteArray>> units;
        for (int i = 0; i < 4; ++i) {
            QByteArray i420(size.width() * size.height() * 3 / 2, '\x80');
            for (int y = 0; y < size.height(); ++y)
                for (int x = 0; x < size.width(); ++x) i420[y * size.width() + x] = char((x + y + i * 8) & 0xFF);
            bool key = false;
            const QByteArray au = encoder.encodeI420(i420, i * 66, i == 0, &key);
            if (!au.isEmpty()) units.append({key, au});
        }
        QVERIFY(!units.isEmpty());
        QVERIFY(units.first().first);
        QVERIFY(units.first().second.startsWith(QByteArray("\x00\x00\x00\x01", 4)));

        {
            H264Decoder decoder;
            QVERIFY(decoder.isOpen());
            bool damaged = true;
            const QVideoFrame frame = decoder.decode(units.first().second, &damaged);
            QVERIFY(!damaged);
            QVERIFY(frame.isValid());
            QCOMPARE(frame.size(), size);
            QCOMPARE(frame.pixelFormat(), QVideoFrameFormat::Format_YUV420P);
        }

        ZaloClient client;
        auto* calls = client.calls();
        QVideoSink sink;
        calls->setPeerVideoSink(&sink);
        QSignalSpy sinkSpy(&sink, &QVideoSink::videoFrameChanged);
        QSignalSpy activeSpy(calls, &CallBridge::peerVideoChanged);
        calls->injectUiLineForTesting(R"({"type":"state","phase":"connected","video":true,"name":"Fixture","since":1})");

        QByteArray stream;
        auto appendUnit = [&stream](bool key, const QByteArray& au) {
            stream += QByteArray(R"({"type":"video","key":)") + (key ? "true" : "false")
                      + R"(,"codec":"avc1.42E01E","bin":)" + QByteArray::number(au.size()) + "}\n" + au;
        };
        if (units.size() > 1) appendUnit(false, units.at(1).second);
        for (const auto& u : units) appendUnit(u.first, u.second);
        calls->injectUiBytesForTesting(stream.left(7));
        calls->injectUiBytesForTesting(stream.mid(7));

        QTRY_VERIFY_WITH_TIMEOUT(sinkSpy.count() >= 1, 5000);
        QCOMPARE(sink.videoFrame().size(), size);
        QVERIFY(calls->peerVideoActive());
        QVERIFY(activeSpy.count() >= 1);

        calls->injectUiLineForTesting(R"({"type":"close"})");
        calls->hangup();
        QVERIFY(!calls->peerVideoActive());
        QVERIFY(!sink.videoFrame().isValid());
    }

void TestSystem::testCameraSenderEncodesFrames() {
        if (!OpenH264::instance().available())
            QSKIP(qPrintable("OpenH264 unavailable: " + OpenH264::instance().unavailableReason()));
        auto makeFrame = [](int w, int h, int shade) {
            QVideoFrame frame(QVideoFrameFormat(QSize(w, h), QVideoFrameFormat::Format_BGRA8888));
            if (!frame.map(QVideoFrame::WriteOnly)) return QVideoFrame();
            for (int y = 0; y < h; ++y) {
                uchar* row = frame.bits(0) + y * frame.bytesPerLine(0);
                for (int x = 0; x < w; ++x) {
                    row[x * 4 + 0] = uchar((x + shade) & 0xff);
                    row[x * 4 + 1] = uchar((y * 2) & 0xff);
                    row[x * 4 + 2] = uchar(shade & 0xff);
                    row[x * 4 + 3] = 0xff;
                }
            }
            frame.unmap();
            return frame;
        };
        const QByteArray i420 = frameToI420(makeFrame(640, 480, 10), QSize(320, 180));
        QCOMPARE(i420.size(), 320 * 180 * 3 / 2);

        auto nonZeroBytes = [](const QByteArray& buf) {
            for (char ch : buf) {
                if (ch != 0) return true;
            }
            return false;
        };
        auto makeYuvFrame = [](int w, int h, QVideoFrameFormat::PixelFormat fmt) {
            QVideoFrame frame(QVideoFrameFormat(QSize(w, h), fmt));
            if (!frame.map(QVideoFrame::WriteOnly)) return QVideoFrame();
            for (int r = 0; r < h; ++r) {
                uchar* line = frame.bits(0) + r * frame.bytesPerLine(0);
                if (fmt == QVideoFrameFormat::Format_YUYV) {
                    for (int c = 0; c < w; c += 2) {
                        line[c * 2 + 0] = uchar((r + c + 16) & 0xff);
                        line[c * 2 + 1] = 90;
                        line[c * 2 + 2] = uchar((r + c + 17) & 0xff);
                        line[c * 2 + 3] = 160;
                    }
                } else {
                    std::memset(line, uchar(64 + (r & 0x3f)), size_t(w));
                }
            }
            if (fmt == QVideoFrameFormat::Format_YUV420P) {
                for (int r = 0; r < h / 2; ++r) {
                    std::memset(frame.bits(1) + r * frame.bytesPerLine(1), 96, size_t(w / 2));
                    std::memset(frame.bits(2) + r * frame.bytesPerLine(2), 144, size_t(w / 2));
                }
            } else if (fmt == QVideoFrameFormat::Format_NV12) {
                for (int r = 0; r < h / 2; ++r) {
                    uchar* uv = frame.bits(1) + r * frame.bytesPerLine(1);
                    for (int c = 0; c < w / 2; ++c) {
                        uv[c * 2] = 96;
                        uv[c * 2 + 1] = 144;
                    }
                }
            }
            frame.unmap();
            return frame;
        };
        for (const auto fmt : {QVideoFrameFormat::Format_YUV420P, QVideoFrameFormat::Format_NV12,
                                QVideoFrameFormat::Format_YUYV}) {
            const QByteArray exact = frameToI420(makeYuvFrame(320, 180, fmt), QSize(320, 180));
            QCOMPARE(exact.size(), 320 * 180 * 3 / 2);
            QVERIFY(nonZeroBytes(exact));
            const QByteArray cropped = frameToI420(makeYuvFrame(640, 480, fmt), QSize(320, 180));
            QCOMPARE(cropped.size(), 320 * 180 * 3 / 2);
            QVERIFY(nonZeroBytes(cropped));
        }

        CameraSender sender;
        sender.setProfile(QSize(321, 181), 15, 200000);
        QCOMPARE(sender.size(), QSize(320, 180));
        QList<bool> keys;
        QList<QByteArray> units;
        QList<QSize> sizes;
        connect(&sender, &CameraSender::frameEncoded, this, [&](bool key, const QByteArray& au, int w, int h) {
            keys << key;
            units << au;
            sizes << QSize(w, h);
        });
        sender.processFrame(makeFrame(640, 480, 0));
        QCOMPARE(keys.size(), 1);
        QVERIFY(keys.first());
        QVERIFY(units.first().startsWith(QByteArray("\x00\x00\x00\x01", 4)) || units.first().startsWith(QByteArray("\x00\x00\x01", 3)));
        sender.processFrame(makeFrame(640, 480, 5));
        QCOMPARE(keys.size(), 1);
        QTest::qWait(80);
        sender.processFrame(makeFrame(640, 480, 9));
        QCOMPARE(keys.size(), 2);
        QVERIFY(!keys.last());
        sender.requestKeyFrame();
        QTest::qWait(80);
        sender.processFrame(makeFrame(640, 480, 13));
        QVERIFY(keys.last());
        sender.setProfile(QSize(640, 360), 15, 300000);
        QTest::qWait(80);
        sender.processFrame(makeFrame(640, 480, 17));
        QVERIFY(keys.last());
        QCOMPARE(sizes.first(), QSize(320, 180));
        QCOMPARE(sizes.last(), QSize(640, 360));

        H264Decoder decoder;
        QVERIFY(decoder.isOpen());
        bool damaged = false;
        const QVideoFrame decoded = decoder.decode(units.first(), &damaged);
        QVERIFY(!damaged);
        QVERIFY(decoded.isValid());
        QCOMPARE(decoded.size(), QSize(320, 180));

        CallBridge bridge(nullptr);
        if (!CameraSender::cameraAvailable()) {
            QVERIFY(!bridge.cameraAvailable());
            bridge.setCamera(true);
            QVERIFY(!bridge.cameraOn());
            QCOMPARE(bridge.cameraError(), QString("no_camera"));
        }
    }

void TestSystem::testCallStartLaunchesEngine() {
        CallBridge bridge(nullptr);
        QVERIFY(bridge.isAvailable());
        bridge.startVoiceCall(QStringLiteral("u-engine-test"), QStringLiteral("Peer"), QString());
        auto* process = bridge.findChild<QProcess*>();
        QVERIFY(process != nullptr);
        QVERIFY(process->waitForStarted(5000));
        QCOMPARE(QFileInfo(process->program()).fileName(), QStringLiteral("sen-call"));
    }

void TestSystem::testCallEngineDiscovery() {
        const QString engine = CallBridge::findEngine();
        QVERIFY(!engine.isEmpty());
        QCOMPARE(QFileInfo(engine).fileName(), QStringLiteral("sen-call"));
        const QString audio = CallBridge::audioEngineFor(engine);
        QVERIFY(!audio.isEmpty());
        QCOMPARE(QFileInfo(audio).fileName(), QStringLiteral("sen-call-audio"));
        QVERIFY(CallBridge::audioEngineFor(QString()).isEmpty());
        QVERIFY(CallBridge::audioEngineFor(QStringLiteral("/nonexistent/sen-call")).isEmpty());
    }

void TestSystem::testCallMinimizeAndNetworkRetry() {
        ZaloClient client;
        ThemeManager themeMgr;
        SystemTrayController trayCtrl;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));

        ConversationItem conv;
        conv.id = QStringLiteral("u-call-chat");
        conv.name = QStringLiteral("Call Friend");
        client.conversationModel()->setConversations({conv});
        client.selectConversation(conv.id, conv.name, QString());

        QQmlApplicationEngine engine;
        engine.addImageProvider(QStringLiteral("avatar"), new AvatarImageProvider);
        engine.addImageProvider(QStringLiteral("cover"), new AvatarImageProvider(false));
        engine.addImageProvider(QStringLiteral("media"), new AvatarImageProvider(false));
        engine.addImageProvider(QStringLiteral("icon"), new Sen::Core::Platform::IconImageProvider);
        engine.addImageProvider("appicon", new Sen::Core::Platform::AppIconImageProvider);
        engine.addImportPath(QStringLiteral("qrc:/"));
        engine.addImportPath(QStringLiteral("qrc:/qt/qml"));
        loadMainWindow(engine);
        auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().value(0));
        QVERIFY(window != nullptr);
        QObject::connect(&client, &ZaloClient::windowActivationRequested, window, [window]() {
            QMetaObject::invokeMethod(window, "showAndActivate");
        });
        window->resize(1280, 800);
        window->show();
        QVERIFY(QTest::qWaitForWindowExposed(window));
        QTest::qWait(150);

        auto* calls = client.calls();
        calls->injectUiLineForTesting(R"({"type":"state","phase":"connected","video":false,"name":"Call Friend","since":1000})");
        QTRY_VERIFY_WITH_TIMEOUT(window->findChild<QQuickItem*>(QStringLiteral("callOverlayRoot")) != nullptr, 2000);
        auto* overlay = window->findChild<QQuickItem*>(QStringLiteral("callOverlayRoot"));
        auto* callCard = window->findChild<QQuickItem*>(QStringLiteral("callCard"));
        auto* minBtn = window->findChild<QQuickItem*>(QStringLiteral("callMinimizeBtn"));
        QVERIFY(overlay && callCard && minBtn);
        QCOMPARE(overlay->property("minimized").toBool(), false);

        const QPoint minCenter = minBtn->mapToScene(QPointF(minBtn->width() / 2.0, minBtn->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, minCenter);
        QTRY_VERIFY_WITH_TIMEOUT(overlay->property("minimized").toBool(), 1000);
        QCOMPARE(callCard->width(), 300.0);

        auto* msgInput = window->findChild<QQuickItem*>(QStringLiteral("msgInput"));
        QVERIFY(msgInput != nullptr);
        const QPoint inputCenter = msgInput->mapToScene(QPointF(msgInput->width() / 2.0, msgInput->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, inputCenter);
        QTRY_VERIFY_WITH_TIMEOUT(msgInput->hasActiveFocus(), 1000);
        QSignalSpy sentSpy(&client, &ZaloClient::messageSent);
        for (const QChar ch : QStringLiteral("dang goi")) {
            if (ch == QLatin1Char(' ')) QTest::keyClick(window, Qt::Key_Space);
            else QTest::keyClick(window, Qt::Key(Qt::Key_A + ch.toUpper().unicode() - 'A'));
        }
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE_WITH_TIMEOUT(sentSpy.count(), 1, 1000);
        QCOMPARE(sentSpy.at(0).at(0).toString(), QStringLiteral("dang goi"));

        auto* expandBtn = window->findChild<QQuickItem*>(QStringLiteral("callExpandBtn"));
        QVERIFY(expandBtn != nullptr);
        const QPoint expCenter = expandBtn->mapToScene(QPointF(expandBtn->width() / 2.0, expandBtn->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, expCenter);
        QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("minimized").toBool(), 1000);

        if (Sen::Core::Call::CameraSender::encoderAvailable() && Sen::Core::Call::CameraSender::screenAvailable()) {
            calls->setScreenShare(true);
            QTRY_VERIFY_WITH_TIMEOUT(overlay->property("minimized").toBool(), 1000);
            calls->setScreenShare(false);
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              expandBtn->mapToScene(QPointF(expandBtn->width() / 2.0, expandBtn->height() / 2.0)).toPoint());
            QTRY_VERIFY_WITH_TIMEOUT(!overlay->property("minimized").toBool(), 1000);
        }

        calls->injectUiLineForTesting(R"({"type":"state","phase":"connected","video":true,"name":"Call Friend","since":1000,"micVolume":82})");
        calls->injectUiLineForTesting(R"({"type":"micLevel","level":6})");
        QTRY_COMPARE_WITH_TIMEOUT(trayCtrl.callPhase(), QStringLiteral("connected"), 1000);
        QVERIFY(trayCtrl.toolTip().contains(QStringLiteral("Call Friend")));
        QVERIFY(trayCtrl.callStatusAction()->isVisible());
        QVERIFY(trayCtrl.callMuteAction()->isVisible());
        QVERIFY(trayCtrl.callSpeakerAction()->isVisible());
        QVERIFY(trayCtrl.callCameraAction()->isVisible());
        QVERIFY(trayCtrl.callHangupAction()->isVisible());

        trayCtrl.callMuteAction()->trigger();
        QCOMPARE(calls->muted(), true);
        QCOMPARE(trayCtrl.callMuteAction()->isChecked(), true);
        trayCtrl.callMuteAction()->trigger();
        QCOMPARE(calls->muted(), false);
        trayCtrl.callSpeakerAction()->trigger();
        QCOMPARE(calls->speakerOff(), true);

        QCOMPARE(calls->micVolume(), 82);
        QCOMPARE(calls->micLevel(), 6);
        auto* settingsBtn = window->findChild<QQuickItem*>(QStringLiteral("callSettingsBtn"));
        auto* deviceMenu = window->findChild<QQuickItem*>(QStringLiteral("callDeviceMenu"));
        QVERIFY(settingsBtn && deviceMenu);
        QTRY_VERIFY_WITH_TIMEOUT(settingsBtn->isVisible(), 1000);
        QCOMPARE(deviceMenu->isVisible(), false);
        const QPoint settingsCenter = settingsBtn->mapToScene(QPointF(settingsBtn->width() / 2.0, settingsBtn->height() / 2.0)).toPoint();
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, settingsCenter);
        QTRY_VERIFY_WITH_TIMEOUT(deviceMenu->isVisible(), 1000);
        calls->setMicVolume(65);
        QCOMPARE(calls->micVolume(), 65);
        calls->selectAudioDevice(QStringLiteral("mic"), QStringLiteral("test_mic_id"));
        calls->selectAudioDevice(QStringLiteral("speaker"), QStringLiteral("test_spk_id"));
        QCOMPARE(calls->selectedMicId(), QStringLiteral("test_mic_id"));
        QCOMPARE(calls->selectedSpeakerId(), QStringLiteral("test_spk_id"));

        const bool prevCloseToTray = client.closeToTray();
        client.setTrayAvailableForTesting(1);
        client.setCloseToTray(false);
        window->close();
        QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(), 1000);
        QCOMPARE(calls->phase(), QStringLiteral("connected"));
        QCOMPARE(trayCtrl.callPhase(), QStringLiteral("connected"));

        trayCtrl.callStatusAction()->trigger();
        QTRY_VERIFY_WITH_TIMEOUT(window->isVisible(), 1000);

        client.setTrayAvailableForTesting(0);
        overlay->setProperty("minimized", false);
        window->close();
        QTRY_VERIFY_WITH_TIMEOUT(overlay->property("minimized").toBool(), 1000);
        QVERIFY(window->isVisible());
        QCOMPARE(calls->phase(), QStringLiteral("connected"));
        window->showNormal();
        overlay->setProperty("minimized", false);

        trayCtrl.callHangupAction()->trigger();
        QTRY_COMPARE_WITH_TIMEOUT(calls->phase(), QString(), 1000);
        QCOMPARE(trayCtrl.callPhase(), QString());
        QVERIFY(!trayCtrl.callStatusAction()->isVisible());
        QVERIFY(!trayCtrl.callHangupAction()->isVisible());

        client.setTrayAvailableForTesting(1);
        window->hide();
        QTRY_VERIFY_WITH_TIMEOUT(!window->isVisible(), 1000);
        QCoreApplication::processEvents();
        calls->injectUiLineForTesting(R"({"type":"state","phase":"incoming","video":false,"name":"Incoming Friend"})");
        QTRY_VERIFY_WITH_TIMEOUT(window->isVisible(), 1000);
        QCOMPARE(trayCtrl.callPhase(), QStringLiteral("incoming"));
        QVERIFY(trayCtrl.callAcceptAction()->isVisible());
        trayCtrl.callRejectAction()->trigger();
        calls->hangup();
        client.setTrayAvailableForTesting(-1);
        client.setCloseToTray(prevCloseToTray);
        QSettings().remove(QStringLiteral("settings/closeToTray"));
        calls->selectAudioDevice(QStringLiteral("mic"), QString());
        calls->selectAudioDevice(QStringLiteral("speaker"), QString());

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        int hits = 0;
        connect(&server, &QTcpServer::newConnection, this, [&server, &hits]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                const int attempt = ++hits;
                connect(sock, &QTcpSocket::readyRead, sock, [sock, attempt]() {
                    sock->readAll();
                    if (attempt == 1) {
                        sock->write("HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                    } else {
                        const QByteArray body = R"({"error_code":0,"data":{"ok":true}})";
                        sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                    + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    }
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        auto* session = client.apiClient()->session();
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        session->setLoginInfoForTesting(QJsonObject{
            {"uid", "u-me"},
            {"zpw_enk", QString::fromLatin1(QByteArray(32, 'A').toBase64())},
            {"zpw_service_map_v3", QJsonObject{{"chat", QJsonArray{baseUrl}}}}
        });
        bool apiDone = false;
        bool apiOk = false;
        QJsonValue apiData;
        session->apiGet(QStringLiteral("chat"), QStringLiteral("/api/test/retry"), QJsonObject{},
                        [&](bool ok, const QJsonValue& data, const QString&, int) {
            apiDone = true;
            apiOk = ok;
            apiData = data;
        });
        QTRY_VERIFY_WITH_TIMEOUT(apiDone, 3000);
        QCOMPARE(apiOk, true);
        QCOMPARE(hits, 2);
        QCOMPARE(apiData.toObject().value("ok").toBool(), true);
    }

void TestSystem::testCallHangupPreUiSocketAndGroupSignalParams() {
        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));

        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QByteArray capturedUrl;
        bool requestDone = false;
        connect(&server, &QTcpServer::newConnection, this, [&]() {
            while (QTcpSocket* sock = server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [&, sock]() {
                    const QByteArray raw = sock->readAll();
                    const int sp1 = raw.indexOf(' ');
                    const int sp2 = raw.indexOf(' ', sp1 + 1);
                    if (sp1 >= 0 && sp2 > sp1) capturedUrl = raw.mid(sp1 + 1, sp2 - sp1 - 1);
                    const QByteArray body = R"({"error_code":0,"data":{"ok":true}})";
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: "
                                + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
                    sock->disconnectFromHost();
                    requestDone = true;
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });

        const QString keyB64 = QString::fromLatin1(QByteArray(32, 'B').toBase64());
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
        client.apiClient()->session()->setLoginInfoForTesting(QJsonObject{
            {"uid", "u-me"},
            {"zpw_enk", keyB64},
            {"zpw_service_map_v3", QJsonObject{{"voice_call", QJsonArray{baseUrl}}}}
        });

        auto* calls = client.calls();
        calls->callSendSignalForTesting(12438, QJsonObject{
            {"callId", 1456789012},
            {"hostCall", 777001},
            {"data", "{}"}
        });
        QTRY_VERIFY_WITH_TIMEOUT(requestDone, 3000);
        const QUrlQuery q(QUrl(QString::fromUtf8(capturedUrl)).query(QUrl::FullyDecoded));
        const QString encParams = QUrl::fromPercentEncoding(q.queryItemValue(QStringLiteral("params"), QUrl::FullyEncoded).toUtf8());
        bool decOk = false;
        const QByteArray dec = Sen::Core::Network::ZaloCrypto::decodeAES(keyB64, encParams, &decOk);
        QVERIFY(decOk);
        const QJsonObject obj = QJsonDocument::fromJson(dec).object();
        QCOMPARE(obj.value("callId").toInt(), 1456789012);
        QCOMPARE(obj.value("hostCall").toInt(), 777001);
        QVERIFY(!obj.contains(QStringLiteral("calleeId")));
        QVERIFY(!obj.contains(QStringLiteral("callType")));
        QVERIFY(!obj.contains(QStringLiteral("partners")));
        QVERIFY(!obj.contains(QStringLiteral("groupId")));

        if (calls->isAvailable()) {
            calls->startVoiceCall(QStringLiteral("u-cancel"), QStringLiteral("Cancel Target"), QString());
            QCOMPARE(calls->phase(), QStringLiteral("outgoing"));
            calls->hangup();
            QCOMPARE(calls->phase(), QString());
            QCOMPARE(calls->pendingEngineFrameCountForTesting(), 0);
        } else {
            calls->injectUiLineForTesting(R"({"type":"state","phase":"outgoing","video":false,"name":"Cancel Target"})");
            QCOMPARE(calls->phase(), QStringLiteral("outgoing"));
            calls->hangup();
            QCOMPARE(calls->phase(), QString());
        }
    }

void TestSystem::testBankCardAndScreenShare() {
        QCOMPARE(ZaloClient::bankShortNameForBin(970436), QStringLiteral("Vietcombank"));

        ZaloClient client;
        client.setLoggedInForTesting(true);
        client.setMyUidForTesting(QStringLiteral("u-me"));
        client.selectConversation(QStringLiteral("u-bank-peer"), QStringLiteral("Bank Peer"), QString());

        const QJsonObject bankParams{
            {"action", "zinstant.bankcard"},
            {"binBank", 970422},
            {"numAccBank", "0987654321"},
            {"nameAccBank", "TRAN THI B"}
        };
        const QJsonObject bankRaw{
            {"msgId", "77001"},
            {"cliMsgId", "77001"},
            {"uidFrom", "u-bank-peer"},
            {"idTo", "u-me"},
            {"msgType", "chat.webcontent"},
            {"ts", QDateTime::currentMSecsSinceEpoch()},
            {"content", QJsonObject{
                {"title", "MB Bank · 0987654321"},
                {"action", "zinstant.bankcard"},
                {"params", QString::fromUtf8(QJsonDocument(bankParams).toJson(QJsonDocument::Compact))}
            }}
        };
        emit client.apiClient()->session()->messagesReceived(QJsonArray{bankRaw}, false, false);
        QCOMPARE(client.messageModel()->rowCount(), 1);
        const auto idx = client.messageModel()->index(0, 0);
        QCOMPARE(client.messageModel()->data(idx, MessageModel::MessageTypeRole).toString(), QStringLiteral("bankcard"));
        const QVariantMap extra = client.messageModel()->data(idx, MessageModel::ExtraRole).toMap();
        QCOMPARE(extra.value("bankName").toString(), QStringLiteral("MB Bank"));
        QCOMPARE(extra.value("accountNumber").toString(), QStringLiteral("0987654321"));
        QCOMPARE(extra.value("accountHolder").toString(), QStringLiteral("TRAN THI B"));

        QImage shot(64, 36, QImage::Format_RGB32);
        shot.fill(Qt::darkBlue);
        const QByteArray i420 = Sen::Core::Call::imageToI420(shot, QSize(32, 18));
        QCOMPARE(i420.size(), 32 * 18 * 3 / 2);

        if (Sen::Core::Call::OpenH264::instance().available()) {
            Sen::Core::Call::CameraSender sender;
            QList<QSize> encodedSizes;
            QList<bool> encodedKeys;
            connect(&sender, &Sen::Core::Call::CameraSender::frameEncoded, this,
                    [&](bool key, const QByteArray&, int w, int h) {
                encodedKeys << key;
                encodedSizes << QSize(w, h);
            });

            QImage fhd(1920, 1080, QImage::Format_RGB32);
            fhd.fill(Qt::darkGreen);
            sender.processScreenImage(fhd);
            QCOMPARE(encodedSizes.size(), 1);
            QCOMPARE(encodedKeys.first(), true);
            QCOMPARE(encodedSizes.first(), QSize(1280, 720));

            QTest::qWait(110);
            QImage ratio1610(1920, 1200, QImage::Format_RGB32);
            ratio1610.fill(Qt::darkCyan);
            sender.processScreenImage(ratio1610);
            QCOMPARE(encodedSizes.size(), 2);
            QCOMPARE(encodedSizes.last(), QSize(1152, 720));

            if (Sen::Core::Call::CameraSender::screenAvailable()) {
                QQuickWindow win;
                win.resize(320, 180);
                win.show();
                QVERIFY(QTest::qWaitForWindowExposed(&win));

                Sen::Core::Call::CameraSender liveSender;
                QVideoSink previewSink;
                QSignalSpy previewSpy(&previewSink, &QVideoSink::videoFrameChanged);
                QSignalSpy liveEncSpy(&liveSender, &Sen::Core::Call::CameraSender::frameEncoded);
                liveSender.setPreviewSink(&previewSink);
                liveSender.setEncodingEnabled(true);
                QVERIFY(liveSender.startScreen());
                QTRY_VERIFY_WITH_TIMEOUT(previewSpy.count() >= 1 && liveEncSpy.count() >= 1, 2000);
                QCOMPARE(liveEncSpy.first().at(0).toBool(), true);
                liveSender.stop();
            }
        }

        auto* calls = client.calls();
        calls->injectUiLineForTesting(R"({"type":"state","phase":"connected","video":false,"peerSharing":true,"name":"Peer","since":10})");
        QCOMPARE(calls->peerSharing(), true);
        if (Sen::Core::Call::CameraSender::encoderAvailable() && Sen::Core::Call::CameraSender::screenAvailable()) {
            calls->setScreenShare(true);
            QCOMPARE(calls->screenShareOn(), true);
            QCOMPARE(calls->cameraOn(), false);
            calls->setScreenShare(false);
            QCOMPARE(calls->screenShareOn(), false);
        }
        calls->injectUiLineForTesting(R"({"type":"close"})");
        calls->hangup();
        QCOMPARE(calls->peerSharing(), false);
    }

void TestSystem::testVideoCallAndMobileSync() {
        ZaloClient client;
        auto* calls = client.calls();
        QSignalSpy videoFrameSpy(calls, &Sen::Core::Call::CallBridge::videoFrameReceived);

        QByteArray videoStream = QByteArray(R"({"type":"video","key":true,"codec":"h264","bin":4})") + "\n"
                                 + QByteArray("\x00\x00\x00\x01", 4)
                                 + QByteArray(R"({"type":"state","phase":"connected","video":true,"name":"Peer","since":100})") + "\n";
        calls->injectUiBytesForTesting(videoStream);
        QCOMPARE(videoFrameSpy.count(), 1);
        QCOMPARE(calls->isVideo(), true);

        client.selectConversation("conv-1", "Conv 1", "");
        client.sendMessage("Tin nhắn gốc");
        QString msgId = client.messageModel()->data(client.messageModel()->index(0), MessageModel::IdRole).toString();

        client.openForwardModal(msgId, "Tin nhắn gốc");
        QCOMPARE(client.showForwardModal(), true);
        QCOMPARE(client.forwardSourceMsgId(), msgId);

        client.forwardMessage("conv-2", msgId);
        QCOMPARE(client.showForwardModal(), false);
        QCOMPARE(client.messageModel()->threadSize("conv-2"), 1);

        auto* session = client.apiClient()->session();
        QCOMPARE(client.mobileSyncState(), 0);

        QJsonObject confirmCtrl{
            {"act_type", "syncmsgmb"},
            {"act", "user_confirm"},
            {"data", QJsonObject{{"user_action", 1}}}
        };
        emit session->mobileSyncControlReceived(confirmCtrl);
        QCOMPARE(client.mobileSyncState(), 0);

        QJsonObject infoCtrl{
            {"act_type", "syncmsgmb"},
            {"act", "syncmsg_info"},
            {"data", QJsonObject{{"sync_session", "session-123"}}}
        };
        emit session->mobileSyncControlReceived(infoCtrl);
        QCOMPARE(client.mobileSyncState(), 0);

        calls->hangup();
    }

