// SPDX-FileCopyrightText: Copyright 2026 citron Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cmath>

#include <QDesktopServices>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadialGradient>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include "citron/lanterna_signin_dialog.h"

namespace {

constexpr qreal kEmber = 0.25; // waiting for the player
constexpr qreal kBusy = 0.6;
constexpr qreal kLit = 1.0;

const QColor kAmber{0xFF, 0xB5, 0x47};
const QColor kCream{0xFF, 0xE7, 0xB0};

QString Style() {
    return QStringLiteral(
        "LanternaSignInDialog { background: #0E1222; }"
        "QLabel { color: #F3EFE6; background: transparent; }"
        "QLabel#title { font-size: 24px; font-weight: 700; }"
        "QLabel#subtitle, QLabel#footer { color: #A9AECB; }"
        "QLabel#error { color: #FF9AA8; }"
        "QLineEdit { background: #1B2140; color: #F3EFE6; border: 1px solid #343C6E;"
        " border-radius: 10px; padding: 10px 12px; font-size: 14px;"
        " selection-background-color: #FFB547; selection-color: #0E1222; }"
        "QLineEdit:focus { border-color: #FFB547; }"
        "QLineEdit:disabled { color: #7F86A8; }"
        "QPushButton#submit { background: #FFB547; color: #14182E; border: 2px solid #FFB547;"
        " border-radius: 10px; padding: 10px; font-size: 14px; font-weight: 700; }"
        "QPushButton#submit:hover { background: #FFC56E; border-color: #FFC56E; }"
        "QPushButton#submit:focus { border-color: #FFE7B0; }"
        "QPushButton#submit:disabled { background: #6B5535; border-color: #6B5535;"
        " color: #E9DCC4; }"
        "QPushButton#link { background: transparent; color: #FFB547; border: none;"
        " padding: 2px 4px; }"
        "QPushButton#link:hover, QPushButton#link:focus { color: #FFE7B0;"
        " text-decoration: underline; }");
}

QPushButton* MakeLink(const QString& text, QWidget* parent) {
    auto* link = new QPushButton(text, parent);
    link->setObjectName(QStringLiteral("link"));
    link->setCursor(Qt::PointingHandCursor);
    link->setAutoDefault(false); // Enter always means "sign in"
    return link;
}

} // Anonymous namespace

// The Lanterna logo, drawn. Its flame is an ember until the player is signed in.
class LanternaLantern : public QWidget {
public:
    explicit LanternaLantern(QWidget* parent) : QWidget(parent) {
        setFixedWidth(260);
        clock.start();
        auto* timer = new QTimer(this);
        connect(timer, &QTimer::timeout, this, [this] {
            light += (target - light) * 0.08;
            update();
        });
        timer->start(16);
    }

    void SetLight(qreal value) {
        target = value;
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const qreal t = static_cast<qreal>(clock.elapsed()) / 1000.0;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        QLinearGradient night(0, 0, 0, height());
        night.setColorAt(0.0, QColor(0x23, 0x2A, 0x5C));
        night.setColorAt(1.0, QColor(0x14, 0x18, 0x34));
        p.fillRect(rect(), night);

        // The logo lives in a 64x64 square.
        constexpr qreal scale = 3.1;
        p.translate(width() / 2.0 - 32 * scale,
                    height() / 2.0 - 34 * scale + std::sin(t * 1.1) * 3.0);
        p.scale(scale, scale);
        p.setPen(Qt::NoPen);

        const qreal flicker = 0.93 + 0.05 * std::sin(t * 7.3) + 0.03 * std::sin(t * 12.7 + 1.0);
        const QPointF heart(32, 38);
        QRadialGradient glow(heart, 44);
        QColor inner = kAmber;
        inner.setAlphaF(0.55 * light * flicker);
        glow.setColorAt(0.0, inner);
        inner.setAlphaF(0.0);
        glow.setColorAt(1.0, inner);
        p.setBrush(glow);
        p.drawEllipse(heart, 44, 44);

        // Sparks: each one repeats its own climb, only while there is light.
        for (int i = 0; i < 9; ++i) {
            const qreal life = std::fmod(t * (0.16 + 0.02 * (i % 4)) + i * 0.37, 1.0);
            QColor spark = kCream;
            spark.setAlphaF(std::sin(life * M_PI) * 0.8 * light);
            p.setBrush(spark);
            p.drawEllipse(QPointF(32 + std::sin(i * 2.4 + t * 0.6) * (10 + 2 * i), 46 - life * 52),
                          0.45, 0.45);
        }

        const QPen line(kAmber, 3);
        p.setBrush(Qt::NoBrush);
        p.setPen(line);
        p.drawEllipse(QPointF(32, 7.5), 4.5, 4.5);
        p.setBrush(QColor(0x1B, 0x21, 0x40, 170));
        p.drawRoundedRect(QRectF(17, 17, 30, 33), 8, 8);
        p.setPen(Qt::NoPen);
        p.setBrush(kAmber);
        const QPointF shoulders[]{{24, 17}, {40, 17}, {37, 12}, {27, 12}};
        p.drawPolygon(shoulders, 4);
        p.drawRoundedRect(QRectF(19, 50, 26, 6), 3, 3);

        // The flame stands on its base and grows with the light.
        const qreal grow = 0.45 + 0.55 * light;
        p.translate(32, 46);
        p.scale(grow * (2.0 - flicker), grow * flicker);
        p.translate(-32, -46);
        QPainterPath flame(QPointF(32, 24));
        flame.cubicTo(36.5, 29.5, 40, 33, 40, 38.5);
        flame.cubicTo(40, 43.2, 36.4, 46, 32, 46);
        flame.cubicTo(27.6, 46, 24, 43.2, 24, 38.5);
        flame.cubicTo(24, 34, 27.5, 30, 32, 24);
        p.setOpacity(0.35 + 0.65 * light);
        p.fillPath(flame, kAmber);
        QPainterPath core(QPointF(32, 33));
        core.cubicTo(34.2, 35.6, 35.6, 37.4, 35.6, 39.8);
        core.cubicTo(35.6, 42, 34, 43.4, 32, 43.4);
        core.cubicTo(30, 43.4, 28.4, 42, 28.4, 39.8);
        core.cubicTo(28.4, 37.6, 29.9, 35.6, 32, 33);
        p.fillPath(core, kCream);
    }

private:
    QElapsedTimer clock;
    qreal light = 0.0;
    qreal target = kEmber;
};

LanternaSignInDialog::LanternaSignInDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Sign in to Lanterna"));
    setStyleSheet(Style());
    setFixedSize(720, 430);

    lantern = new LanternaLantern(this);

    title = new QLabel(tr("Welcome back"), this);
    title->setObjectName(QStringLiteral("title"));
    title->setTextFormat(Qt::PlainText); // it shows the username later
    title->setWordWrap(true);
    subtitle = new QLabel(tr("Sign in to play online with your friends."), this);
    subtitle->setObjectName(QStringLiteral("subtitle"));
    subtitle->setWordWrap(true);

    form = new QWidget(this);
    email = new QLineEdit(form);
    email->setPlaceholderText(tr("you@example.com"));
    email->setInputMethodHints(Qt::ImhEmailCharactersOnly);
    auto* email_label = new QLabel(tr("E-mail"), form);
    email_label->setBuddy(email);

    password = new QLineEdit(form);
    password->setEchoMode(QLineEdit::Password);
    auto* password_label = new QLabel(tr("Password"), form);
    password_label->setBuddy(password);
    auto* reveal = MakeLink(tr("Show"), form);
    connect(reveal, &QPushButton::clicked, this, [this, reveal] {
        const bool show = password->echoMode() == QLineEdit::Password;
        password->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
        reveal->setText(show ? tr("Hide") : tr("Show"));
    });

    error = new QLabel(form);
    error->setObjectName(QStringLiteral("error"));
    error->setTextFormat(Qt::PlainText);
    error->setWordWrap(true);
    error->setMinimumHeight(36); // two lines, so the window does not jump when it appears

    submit = new QPushButton(tr("Sign in"), form);
    submit->setObjectName(QStringLiteral("submit"));
    submit->setCursor(Qt::PointingHandCursor);
    submit->setDefault(true);
    connect(submit, &QPushButton::clicked, this, &LanternaSignInDialog::Submit);

    auto* footer = new QLabel(tr("No account yet?"), form);
    footer->setObjectName(QStringLiteral("footer"));
    auto* create = MakeLink(tr("Create one on the website"), form);
    connect(create, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://57.156.67.83/#crear")));
    });

    auto* password_row = new QHBoxLayout;
    password_row->addWidget(password_label);
    password_row->addStretch(1);
    password_row->addWidget(reveal);
    auto* footer_row = new QHBoxLayout;
    footer_row->addWidget(footer);
    footer_row->addWidget(create);
    footer_row->addStretch(1);

    auto* fields = new QVBoxLayout(form);
    fields->setContentsMargins(0, 0, 0, 0);
    fields->setSpacing(6);
    fields->addWidget(email_label);
    fields->addWidget(email);
    fields->addSpacing(6);
    fields->addLayout(password_row);
    fields->addWidget(password);
    fields->addWidget(error);
    fields->addWidget(submit);
    fields->addSpacing(4);
    fields->addLayout(footer_row);
    setTabOrder(email, password);
    setTabOrder(password, submit);
    setTabOrder(submit, create);
    setTabOrder(create, reveal);

    auto* column = new QVBoxLayout;
    column->setContentsMargins(36, 28, 36, 24);
    column->setSpacing(6);
    column->addStretch(1);
    column->addWidget(title);
    column->addWidget(subtitle);
    column->addSpacing(12);
    column->addWidget(form);
    column->addStretch(1);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(lantern);
    layout->addLayout(column, 1);
    email->setFocus();
}

void LanternaSignInDialog::Submit() {
    const QString address = email->text().trimmed();
    if (!address.contains(QLatin1Char('@'))) {
        ShowError(tr("Use the e-mail of your account, not your username."));
        email->setFocus();
        return;
    }
    if (password->text().isEmpty()) {
        ShowError(tr("Type your password."));
        return;
    }
    error->clear();
    SetBusy(true);
    emit SignInRequested(address, password->text());
}

void LanternaSignInDialog::SetBusy(bool busy) {
    email->setEnabled(!busy);
    password->setEnabled(!busy);
    submit->setEnabled(!busy);
    submit->setText(busy ? tr("Signing in…") : tr("Sign in"));
    lantern->SetLight(busy ? kBusy : kEmber);
}

void LanternaSignInDialog::ShowError(const QString& message) {
    SetBusy(false);
    error->setText(message);
    password->setFocus();
    password->selectAll();
}

void LanternaSignInDialog::ShowSignedIn(const QString& username) {
    form->hide();
    title->setText(tr("Hi, %1!").arg(username));
    subtitle->setText(tr("Your lantern is lit. See you online."));
    lantern->SetLight(kLit);
    QTimer::singleShot(1800, this, &QDialog::accept);
}
