@echo off
rem APK da WHYNOT LAB. Uso: android\compilar.cmd [-Pabis=arm64-v8a] [outras opcoes do Gradle]
rem APK final (assinado, menor): set TAREFA=assembleRelease antes de chamar.
rem O vcvars64 e preciso porque o JUCE compila o juceaide (ferramenta do Windows) ao configurar o CMake.
setlocal
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
rem O Gradle 8.13 nao roda no Java 25 do Android Studio: usa o JDK 21.
for /d %%j in ("C:\Program Files\Microsoft\jdk-21*") do set "JAVA_HOME=%%j"
where cl >nul 2>&1 || (echo vcvars64 nao carregou o cl & exit /b 1)
if not defined ANDROID_HOME set "ANDROID_HOME=C:\Android\Sdk"
cd /d "%~dp0"
if not defined TAREFA set "TAREFA=assembleDebug"
call "%~dp0gradlew.bat" %TAREFA% %*
