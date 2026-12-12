/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

#include "SecureFile.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace SecureFile {

static QString errnoText(const char *what)
{
    return QStringLiteral("%1: %2").arg(QLatin1String(what), QString::fromLocal8Bit(strerror(errno)));
}

bool writeAtomic(const QString &path, const QByteArray &data, QString *error)
{
    const QByteArray target = QFile::encodeName(path);
    const QByteArray tmp = target + ".tmp-" + QByteArray::number(qint64(getpid()));
    int fd = ::open(tmp.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        if (error) *error = errnoText("open");
        return false;
    }
    bool ok = ::fchmod(fd, 0600) == 0;
    qsizetype done = 0;
    while (ok && done < data.size()) {
        ssize_t n = ::write(fd, data.constData() + done, size_t(data.size() - done));
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            ok = false;
        else
            done += n;
    }
    if (ok)
        ok = ::fsync(fd) == 0;
    if (!ok && error)
        *error = errnoText("write");
    ::close(fd);
    if (ok && ::rename(tmp.constData(), target.constData()) != 0) {
        if (error) *error = errnoText("rename");
        ok = false;
    }
    if (!ok) {
        ::unlink(tmp.constData());
        return false;
    }
    const QByteArray dir = QFile::encodeName(QFileInfo(path).absolutePath());
    int dfd = ::open(dir.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        ::fsync(dfd);
        ::close(dfd);
    }
    return true;
}

QString checkPrivate(const QString &path)
{
    struct stat st;
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
        return QStringLiteral("missing");
    if (!S_ISREG(st.st_mode))
        return QStringLiteral("not a regular file");
    if (st.st_uid != ::getuid())
        return QStringLiteral("owned by another user");
    if (st.st_mode & 077)
        return QStringLiteral("permissions too open");
    return QString();
}

bool readPrivate(const QString &path, QByteArray *out, QString *error)
{
    const QString problem = checkPrivate(path);
    if (!problem.isEmpty()) {
        if (error) *error = problem;
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    *out = f.readAll();
    return true;
}

}
