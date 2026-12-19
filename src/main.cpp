// SPDX-FileCopyrightText: 2026 ModTaker-Launcher contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QApplication>

#include "ui/main_window.hpp"

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("ModTaker Launcher"));
    QApplication::setOrganizationName(QStringLiteral("ModTaker"));

    modtaker::MainWindow window;
    window.show();
    return QApplication::exec();
}
