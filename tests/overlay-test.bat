@call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
@cl /nologo /MT /std:c++17 /EHsc /Isrc tests\overlay-test.cpp build\obj\overlay_store.obj /Fobuild\overlay-test.obj /Febuild\overlay-check.exe && build\overlay-check.exe
