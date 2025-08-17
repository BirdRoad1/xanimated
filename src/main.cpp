#include <QApplication>
#include <QString>
#include <QMainWindow>

using namespace Qt::Literals::StringLiterals;

int main(int argc, char *argv[])
{
	QApplication app(argc, argv);
	QCoreApplication::setOrganizationName("Jose M."_L1);
	QCoreApplication::setApplicationName("xanimated"_L1);
	QCoreApplication::setApplicationVersion("1.0.0"_L1);

	// auto const rec = QApplication::desktop()->screenGeometry();

	QWidget window;
	window.resize(200, 200);
	window.show();
	window.setWindowTitle(QApplication::translate("xanimated", "xanimated"));

	return app.exec();
}