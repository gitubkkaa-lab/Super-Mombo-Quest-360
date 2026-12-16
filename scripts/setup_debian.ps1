# Installs the packages the xsdk toolchain and the Mombo port need inside WSL Debian.
# Asks for the Debian password once (sudo).
wsl.exe -d Debian -- sudo sh -c "apt-get update && apt-get install -y build-essential bison flex texinfo libgmp-dev libmpfr-dev libmpc-dev curl xz-utils patch python3 python3-pil python3-yaml cmake ninja-build git"
Write-Host ""
Write-Host "== Pacotes instalados. Pode voltar para o Claude. =="
