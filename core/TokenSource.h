/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */
#pragma once

#include "ChatTypes.h"

#include <QObject>
#include <functional>

// Supplies OAuth access tokens; refreshes them when needed.
class TokenSource
{
public:
    using Callback = std::function<void(const QString &token, const ChatError &error)>;
    virtual ~TokenSource() = default;
    virtual void withToken(QObject *context, bool forceRefresh, Callback callback) = 0;
};
