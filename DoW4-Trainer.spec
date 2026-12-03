# PyInstaller build definition: python -m PyInstaller --noconfirm DoW4-Trainer.spec
import os

HERE = os.path.abspath(SPECPATH)
# Qt parts the trainer does not use (QML, OpenGL software renderer, PDF, network, translations ...)
DROP = ("opengl32sw", "qt6quick", "qt6qml", "qt6pdf", "qt6opengl", "qt6network", "qt6virtualkeyboard",
        "qtnetwork", "qtqml", "qtquick", "qtopengl", "qdirect2d", "qoffscreen", "qminimal", "qtvirtualkeyboard",
        "translations", "qwebp", "qtiff", "qgif", "qicns", "qpdf", "qjpeg", "qwbmp", "qtga", "qtuiotouch",
        "libcrypto-3.dll", "libssl-3.dll")  # Qt's own OpenSSL copy; Python's ssl uses the -x64 one


def keep(entry):
    name = entry[0].replace("\\", "/").lower()
    return not any(d in name for d in DROP)


a = Analysis([os.path.join(HERE, "trainer.py")],
             pathex=[HERE],
             datas=[(os.path.join(HERE, "agent"), "agent"), (os.path.join(HERE, "res"), "res")],
             excludes=["tkinter", "pygame", "numpy", "matplotlib", "PIL", "unittest", "pydoc", "xmlrpc",
                       "PySide6.QtNetwork", "PySide6.QtQml", "PySide6.QtQuick", "PySide6.QtOpenGL", "PySide6.QtPdf"])
a.binaries = [b for b in a.binaries if keep(b)]
a.datas = [d for d in a.datas if keep(d)]
pyz = PYZ(a.pure)
exe = EXE(pyz, a.scripts, a.binaries, a.datas, [], name="DoW4-Trainer", console=False, upx=False,
          icon=os.path.join(HERE, "res", "logo.ico"))
