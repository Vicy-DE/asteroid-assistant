/*
 * Copyright (C) 2026 Vicy-DE <maier_victor@web.de>
 * SPDX-License-Identifier: GPL-3.0-only
 */

import QtQuick
import org.asteroid.controls
import org.asteroid.utils
import Nemo.KeepAlive
import Nemo.Ngf
import org.asteroid.assistant

Application {
    id: app

    centerColor: "#10202E"
    outerColor: "#000000"

    readonly property bool screenOn: blanking.status === DisplayBlanking.On
                                     && Qt.application.state === Qt.ApplicationActive

    // Hold the CPU awake only while recording, transcribing or streaming.
    KeepAlive {
        enabled: Assistant.busy
    }

    DisplayBlanking {
        id: blanking
        preventBlanking: Assistant.state === "arming" || Assistant.state === "recording"
                         || (Assistant.state === "streaming" && Qt.application.state === Qt.ApplicationActive)
                         || Assistant.setupActive
    }

    NonGraphicalFeedback {
        id: pressFeedback
        event: "press"
    }
    NonGraphicalFeedback {
        id: doneFeedback
        event: "notif_strong"
    }

    Connections {
        target: Assistant
        function onListening() { pressFeedback.play() }
        function onRecordingAlmostFull() { pressFeedback.play() }
        function onAnswerReady() {
            if (!app.screenOn)
                doneFeedback.play()
        }
    }

    Component { id: mainPage; MainPage {} }
    Component { id: historyPage; HistoryPage {} }
    Component { id: conversationPage; ConversationPage {} }
    Component { id: settingsPage; SettingsPage {} }
    Component { id: phoneSetupPage; PhoneSetupPage {} }
    Component { id: keyEntryPage; KeyEntryPage {} }
    Component { id: chatGptPage; ChatGptPage {} }
    Component { id: editPage; EditPage {} }
    Component { id: choicePage; ChoicePage {} }

    LayerStack {
        id: layerStack
        firstPage: mainPage
    }

    PlanWelcome {
        anchors.fill: parent
        z: 50
        visible: Assistant.usingChatGptPlan && Assistant.chatgptPlanEnabled && !Assistant.chatgptPlanAcknowledged
    }
}
