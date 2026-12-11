// SPDX-License-Identifier: GPL-2.0-or-later
#include "filesystem-probe.hpp"
#include <QCoreApplication>
#include <cstdio>
#include <iostream>
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	std::string line;
	if (!std::getline(std::cin, line))
		return 1;
	const auto result = folderHealthJson(prepareFolder(folderRequestFromJson(QByteArray::fromStdString(line))));
	std::cout << result.constData() << std::endl;
	return 0;
}
