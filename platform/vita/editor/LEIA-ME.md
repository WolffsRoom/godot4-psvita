# Godot4Vita v0.4 — editor com exportação para PS Vita

Editor Godot 4.8-dev7 para Windows, Linux e macOS com a plataforma **PS Vita** embutida. Não é preciso instalar Python, WSL, VitaSDK nem addon nos projetos.

Extraia a pasta inteira. A pasta `vita/` deve ficar ao lado do executável (`Godot4Vita.exe` no Windows, `Godot4Vita` no Linux; no macOS ela já está dentro de `Godot4Vita.app`). No Windows o editor é portátil: as preferências ficam em `editor_data/` ao lado do executável, graças ao arquivo `_sc_`. Mova sempre a pasta inteira.

## Exportar

1. Abra ou crie um projeto. Projetos salvos com Forward+ ou Mobile abrem em Compatibility, o único renderer deste editor.
2. Em **Projeto > Exportar > Adicionar**, escolha **PS Vita**.
3. Clique **Preparar configurações para PS Vita**. Ele grava substituições `.vita` (Compatibility, 960 × 544, dois workers). Em projetos que vieram da v0.3, clique de novo: as chaves antigas `.Vita` são trocadas por `.vita`.
4. Informe título, um Title ID exclusivo com nove letras maiúsculas/dígitos e a versão no formato 01.00.
5. Campos vazios de Release e imagens usam os arquivos incluídos. **Aplicar padrão PS Vita** restaura esses padrões e o modelo LiveArea **a5**.
6. **Exportar Projeto** gera o `.vpk`. A exportação é sempre Release.

Presets da v0.3 que tinham `Desativado:disabled` em CapUnlocker ou Shader Compiler são convertidos sozinhos na validação.

O projeto **Exemplo/** já tem um preset pronto: gera `Exports/Exemplo.vpk` e a pasta `Exports/exemplovita`.

## Dados separados

**Data > Separate Folder** vem ligado. **Data > Folder Name** define a pasta do jogo (1–64 letras, números, hífen ou sublinhado). A exportação cria, ao lado do VPK, a pasta `<nome>/` com `game.pck` (ou `game_data/` com **Package Format = Game Data (arquivos soltos)**). Instale o VPK pelo VitaShell e copie a pasta inteira para `ux0:data/`, ficando `ux0:data/<nome>/game.pck`. Os logs do jogo ficam em `ux0:data/<nome>/logs/`.

Desligue **Separate Folder** para pôr tudo dentro do VPK.

Ao reexportar, a pasta anterior do mesmo Title ID é guardada com sufixo `.previous-...`. Pastas `.partial-...` são tentativas incompletas e não devem ir para o Vita.

## Opções de desempenho

- **Performance > CapUnlocker**: `disabled` não usa o quarto núcleo; `optional` usa quando o plugin está instalado; `required` impede a abertura sem ele. Instale `CapUnlocker.skprx` na seção `*KERNEL` do `ur0:tai/config.txt` e reinicie.
- **Performance > PCK Prefetch**: com CapUnlocker, lê à frente as leituras sequenciais do `game.pck` no quarto núcleo.
- **Textures > GPU Format**: **RGBA4444** (padrão, metade da memória de vídeo) ou **RGBA8888** (cores e transparências mais fiéis). Confira fontes, gradientes e alpha suave no aparelho. Detalhes em **RGBA4444.md**.

Para medir no aparelho: `print()` vai para `godot_stdout.log`; o `godot_stderr.log` traz linhas `[vita-prof]` com tempo médio e máximo de quadro e quadros lentos. A opção de projeto `debug/vita/profile_nodes` lista os nós mais caros.

## Compilador de shaders (experimental)

**Rendering > Shader Compiler** (`disabled`, `safe`, `experimental`) compila no Vita os shaders CanvasItem do projeto, usando o `libshacccg.suprx` do próprio console em `ur0:data/` (ele nunca vai no VPK; extraia com ShaRKF00D). Só shaders de fragmento são traduzidos: `vertex()`, `varying`, `light()`, matrizes e Light2D ainda não. O motivo de cada shader recusado fica no `godot_stderr.log`.

Os programas compilados ficam em `ux0:data/<nome>/shadercache/`. Apague essa pasta depois de atualizar o runtime. Mantenha `disabled` em versões públicas até conferir cada shader no aparelho.

## Imagens da LiveArea

PNG indexado de 8 bits (paleta): ícone 128×128, background 840×500 e startup 280×158, no formato dos arquivos de `vita/defaults/`.

## Troféus

A aba **Troféus PS Vita** configura conjuntos, importa conquistas Steam e gera o TRP incluído no VPK. Veja **TROFEUS.md**. O desbloqueio em tempo de execução ainda não existe.

## Alcance

O 2D usa GXM nativo; o 3D GXM é experimental. Não há C#, GDExtension, partículas GPU nem depuração remota no Vita. O Vita precisa de HENkaku/Ensō e kubridge. O editor não é um emulador: teste aparência e desempenho no aparelho.

Esta é uma compilação de desenvolvimento, não uma versão oficial do Godot. O executável não é assinado digitalmente.
