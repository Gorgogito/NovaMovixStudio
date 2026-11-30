<#
.SYNOPSIS
    Copia transiciones de la colección gl-transitions a src/render/transitions, adaptadas al compositor.

.DESCRIPTION
    El único cambio es que cada parámetro (`uniform`) pasa a ser una constante con su valor por
    defecto; la cabecera con el autor y la licencia se conserva. El envoltorio común
    (preambulo.glsl y epilogo.glsl) lo añade CMake al compilar. Solo lee los archivos .glsl de la
    colección: no ejecuta nada de ella.

.EXAMPLE
    git clone --depth 1 https://github.com/gl-transitions/gl-transitions.git C:\temp\gl
    ./scripts/importar-transiciones.ps1 -Origen C:\temp\gl -Nombres Cube, Doorway
#>
param(
    [Parameter(Mandatory)][string] $Origen,
    [Parameter(Mandatory)][string[]] $Nombres,
    [string] $Destino = (Join-Path $PSScriptRoot '..\src\render\transitions')
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Destino | Out-Null

# `uniform float x; // = 0.5` y `uniform float x /* = 0.5 */;`
$patrones = @(
    '(?m)^[ \t]*uniform[ \t]+(?<tipo>\w+)[ \t]+(?<nombre>\w+)[ \t]*/\*[ \t]*=?[ \t]*(?<valor>[^*]+?)[ \t]*;?[ \t]*\*/[ \t]*;[^\r\n]*',
    '(?m)^[ \t]*uniform[ \t]+(?<tipo>\w+)[ \t]+(?<nombre>\w+)[ \t]*;[ \t]*(//|/\*)[ \t]*=?[ \t]*(?<valor>[^\r\n]+)'
)

foreach ($nombre in $Nombres) {
    $archivo = Join-Path $Origen "transitions\$nombre.glsl"
    $texto = (Get-Content -LiteralPath $archivo -Raw).Replace("`r`n", "`n")
    if ($texto -match '(?m)^\s*uniform\s+sampler') { throw "$nombre necesita una textura propia" }
    if ($texto -notmatch '(?im)^\s*(//|\*)?\s*licen[sc]e\s*:?\s*(MIT|BSD)') { throw "$nombre no declara una licencia MIT o BSD" }
    foreach ($patron in $patrones) {
        $texto = [regex]::Replace($texto, $patron, [System.Text.RegularExpressions.MatchEvaluator] {
                param($m)
                # El valor termina en el primer punto y coma o comentario.
                $valor = ($m.Groups['valor'].Value -replace '(;|//|\*/).*$', '').Trim()
                "const $($m.Groups['tipo'].Value) $($m.Groups['nombre'].Value) = $valor;"
            })
    }
    if ($texto -match '(?m)^\s*uniform\s') { throw "$nombre tiene un parámetro sin valor por defecto reconocible" }
    # Nombres que en HLSL (Windows) son palabras reservadas.
    $texto = $texto -creplace '\bsigned\b(?!\s+distance)', 'movixSigned'
    $salida = Join-Path $Destino "$nombre.glsl"
    [IO.File]::WriteAllText($salida, $texto.TrimEnd() + "`n")
}
