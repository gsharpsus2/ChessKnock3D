#include "main_window.hpp"

#include <QApplication>
#include <QSurfaceFormat>

int main(int argc, char* argv[]) {
    // Depth buffer and 4x multisampling. Desktop: OpenGL 3.3 core profile.
    // Browser: OpenGL ES 3.0, which is what WebGL 2 provides.
    QSurfaceFormat format;
#ifdef Q_OS_WASM
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(3, 0);
#else
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
#endif
    format.setDepthBufferSize(24);
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);

    QApplication app(argc, argv);
    MainWindow window;
    window.resize(1560, 940);
    window.show();
    return app.exec();
}
