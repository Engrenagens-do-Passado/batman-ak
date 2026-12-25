# Agentes · Arkham Knight

Antes de editar, leia o [guia do mod](README.md) e o [registro compartilhado dos quatro Arkham](https://github.com/Engrenagens-do-Passado/helen-gamehook/blob/main/docs/arkham-handoff.md). Consulte o grupo `helenhook` no Graphiti. Confira o estado do Git, a revisão integrada e as alterações dos outros agentes antes de editar e novamente antes de publicar.

## Cuidados deste jogo

A edição Steam 13250859 é x64. O painel externo sincroniza vídeos por quadros dos arquivos originais e lê o HUD do gameplay. Preserve o conteúdo nativo em caso de ambiguidade. Uma referência de voz sozinha não identifica o personagem.

Faça regressão em 1280 × 720 e 1920 × 1080, com duas linhas, pausa, perda de foco e saída de cena. Separe a medição de cintilação das legendas da análise de flashes na imagem. Conte os eventos de vídeo e de gameplay separadamente.

## Trabalho compartilhado

- Peça feedback antes de mudanças de arquitetura. Priorize acessibilidade e conforto visual. Valide o jogo somente no Linux com Proton em cópia isolada, sem alterar a instalação da Steam.
- Regenere os dados a partir dos arquivos locais. Extraia legendas em C# e preserve incertezas. Não invente textos ou falantes. Mantenha assets, binários, bancos, deltas, relatórios e capturas fora do Git.
- Registre decisões, testes, falhas e próximo passo na documentação do mod e no Graphiti. Atualize estas instruções quando uma orientação durável mudar. Indique revisão e ambiente, separe evidência estática de teste real e confirme a indexação. Se o serviço estiver indisponível, deixe a pendência explícita.
- Preserve as edições dos demais agentes. Ao integrar, atualize a referência do submódulo e o registro do HelenHook após publicar o commit do mod.
