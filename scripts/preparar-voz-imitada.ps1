<#
.SYNOPSIS
    Prepara el modelo de voz imitada (Chatterbox LatAm, MIT): lo descarga de Hugging Face (3,2 GB), lo
    convierte y lo deja en la carpeta de modelos de Nova MovixStudio (1,4 GB).
.DESCRIPTION
    Necesita Python 3.10 o posterior y git. PyTorch se instala en un entorno aparte, dentro de la carpeta
    de trabajo, que se puede borrar al terminar (hacen falta unos 11 GB libres mientras tanto).
.EXAMPLE
    ./scripts/preparar-voz-imitada.ps1
    ./scripts/preparar-voz-imitada.ps1 -Trabajo D:\temporal\voz
#>
param(
    [string] $Trabajo = (Join-Path $env:TEMP 'nova-voz-imitada'),
    [string] $Modelos = $(if ($env:MOVIX_MODELS_DIR) { $env:MOVIX_MODELS_DIR } else { Join-Path $env:LOCALAPPDATA 'MovixStudio\models' })
)
$ErrorActionPreference = 'Stop'
$revLatam = '27e595bf2fe7be0533ca299d9afafcde08b7cca7'
$revBase = '5bb1f6ee58e50c3b8d408bc82a6d3740c2db6e18'
$revMotor = '23b94672fbae6f2b54d88a86e4fe09f9cb34db7a'
$hf = 'https://huggingface.co'
$archivos = @(
    @('t3_mtl23ls_v2.safetensors', "$hf/ResembleAI/Chatterbox-Multilingual-es-mx-latam/resolve/$revLatam/t3_es_mx_latam.safetensors", 'c66c4517f11c2b35a56e28615c0689deb864cbc411e329552223bbd0a6a063f8'),
    @('s3gen_v3.safetensors', "$hf/ResembleAI/Chatterbox-Multilingual-es-mx-latam/resolve/$revLatam/s3gen_v3.safetensors", '4a46190f3dccc2230fbb3488a930bccc925862ee68f2662433dfcfe93ce6c2cb'),
    @('grapheme_mtl_merged_expanded_v1.json', "$hf/ResembleAI/Chatterbox-Multilingual-es-mx-latam/resolve/$revLatam/grapheme_mtl_merged_expanded_v1.json", '69632f47220a788a52ce2661d096453c5655e9bf25289d89a8d832c46ee07dbf'),
    @('ve.safetensors', "$hf/ResembleAI/chatterbox/resolve/$revBase/ve.safetensors", 'f0921cab452fa278bc25cd23ffd59d36f816d7dc5181dd1bef9751a7fb61f63c'),
    @('conds.pt', "$hf/ResembleAI/chatterbox/resolve/$revBase/conds.pt", '6552d70568833628ba019c6b03459e77fe71ca197d5c560cef9411bee9d87f4e')
)
function Invoke-Paso { param([scriptblock] $Paso) & $Paso; if ($LASTEXITCODE -ne 0) { throw "Falló: $Paso" } }

$origen = Join-Path $Trabajo 'origen'
New-Item -ItemType Directory -Force $origen | Out-Null
foreach ($a in $archivos) {
    $destino = Join-Path $origen $a[0]
    if ((Test-Path $destino) -and (Get-FileHash $destino -Algorithm SHA256).Hash -eq $a[2]) { continue }
    Write-Host "Descargando $($a[0])…"
    # Si la conexión se queda parada, se corta y se reanuda.
    foreach ($i in 1..12) {
        curl.exe -fL -C - --speed-limit 50000 --speed-time 15 -o $destino $a[1]
        if ($LASTEXITCODE -in 0, 33) { break }
    }
    if ((Get-FileHash $destino -Algorithm SHA256).Hash -ne $a[2]) { throw "$($a[0]) no coincide con el esperado: bórralo y repite." }
}

$motor = Join-Path $Trabajo 'chatterbox.cpp'
if (-not (Test-Path $motor)) { Invoke-Paso { git clone -q https://github.com/vricosti/chatterbox.cpp $motor } }
Invoke-Paso { git -C $motor checkout -q $revMotor }

$python = Join-Path $Trabajo 'entorno\Scripts\python.exe'
if (-not (Test-Path $python)) { Invoke-Paso { python -m venv (Join-Path $Trabajo 'entorno') } }
Invoke-Paso { & $python -m pip install -q --disable-pip-version-check torch --index-url https://download.pytorch.org/whl/cpu }
Invoke-Paso { & $python -m pip install -q --disable-pip-version-check numpy safetensors gguf librosa huggingface_hub }

# El conversor espera los nombres y formatos del modelo general, y la tabla de filtros mel, que es fija y
# el archivo .safetensors no trae.
$ajuste = Join-Path $Trabajo 'ajustar.py'
Set-Content $ajuste @'
import sys, torch, librosa
from safetensors.torch import load_file
d = sys.argv[1]
torch.save(load_file(d + '/ve.safetensors'), d + '/ve.pt')
s = load_file(d + '/s3gen_v3.safetensors')
s['tokenizer._mel_filters'] = torch.from_numpy(librosa.filters.mel(sr=16000, n_fft=400, n_mels=128)).float()
torch.save(s, d + '/s3gen.pt')
'@
Invoke-Paso { & $python $ajuste $origen }
$salida = Join-Path $Modelos 'chatterbox-latam'
New-Item -ItemType Directory -Force $salida | Out-Null
Invoke-Paso { & $python "$motor\scripts\convert-t3-mtl-to-gguf.py" --ckpt-dir $origen --quant q8_0 --out "$salida\t3.gguf" | Out-Null }
Invoke-Paso { & $python "$motor\scripts\convert-s3gen-to-gguf.py" --variant mtl --ckpt-dir $origen --quant q8_0 --out "$salida\s3gen.gguf" | Out-Null }
Write-Host "Listo: $salida. Puedes borrar $Trabajo."
