#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include "instance.h"

class InstanceTests : public QObject {
    Q_OBJECT

private slots:
    void aSecondLaunchHandsOver() {
        QTemporaryDir runtime;
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        QFile::setPermissions(runtime.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        Instance first("/a"), other("/b");
        QSignalSpy raised(&first, &Instance::raised);
        QVERIFY(!first.handOver());
        // Another file is another instance's business.
        QVERIFY(!other.handOver());

        qputenv("XDG_ACTIVATION_TOKEN", "token");
        bool handed = false;
        std::unique_ptr<QThread> second(QThread::create([&] { handed = Instance("/a").handOver(); }));
        second->start();
        QTRY_COMPARE(raised.count(), 1);
        QVERIFY(second->wait(2000));
        QVERIFY(handed);
        QCOMPARE(raised[0][0].toString(), QString("token"));
    }
};

QTEST_GUILESS_MAIN(InstanceTests)
#include "instance_tests.moc"
