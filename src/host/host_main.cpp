// host_main.cpp  -  fetchly-native-host: the program the browser starts.
// A small console program (Windows needs a console program for this).

#include <QCoreApplication>

#include "host/NativeHost.h"

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    return runNativeHost(argc, argv);
}
