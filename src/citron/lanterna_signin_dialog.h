// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QDialog>

class QLabel;
class QLineEdit;
class QPushButton;
class LanternaLantern;

// One window with e-mail and password. It never closes on a mistake: the error shows under the
// fields and what was typed stays. LanternaController does the actual sign-in.
class LanternaSignInDialog : public QDialog {
    Q_OBJECT

public:
    explicit LanternaSignInDialog(QWidget* parent);

    void ShowError(const QString& message);
    void ShowSignedIn(const QString& username);

signals:
    void SignInRequested(const QString& email, const QString& password);

private:
    void Submit();
    void SetBusy(bool busy);

    LanternaLantern* lantern;
    QLabel* title;
    QLabel* subtitle;
    QWidget* form;
    QLineEdit* email;
    QLineEdit* password;
    QLabel* error;
    QPushButton* submit;
};
