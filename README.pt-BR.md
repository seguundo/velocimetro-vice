# Velocímetro Vice

Velocímetro para GTA VI com velocidade, giro do motor e marcha, em três visuais para escolher.

> **Precisa do [Kerosene](https://github.com/ACDevkit/Kerosene).** Este mod é um complemento dele e não funciona sozinho.

**[Baixar a versão mais recente](https://github.com/seguundo/velocimetro-vice/releases/latest)** · [English](README.md)

![Os três visuais: Painel Clássico, Digital Anos 80 e Minimalista](visuais.png)

*Imagem ilustrativa: os mostradores são os do mod, sobre um cenário simulado.*

## Visuais

| Visual | Como é |
|---|---|
| **Painel Clássico** (padrão) | Dois relógios com ponteiro: velocidade no grande, giro e marcha no pequeno |
| **Digital Anos 80** | Barras de giro subindo e números de display, como nos carros da época |
| **Minimalista** | Sem fundo: número grande, marcha e uma barra fina de giro |

- **Quatro temas de cor:** Vice, Neon Azul, Clássico Branco e Vermelho Esportivo, em qualquer visual.
- **Luz de dano:** um motor que acende amarelo e depois vermelho.
- **Luzes de troca de marcha**, e giro vermelho perto do corte de cada veículo.
- **Painéis por veículo:** giro grande na moto, bússola no barco e altímetro no avião.
- **Recordes:** máxima e melhor 0 a 100 km/h (0 a 60 mph) de cada modelo, até fechar o jogo.
- **Animação ao entrar** no veículo.
- km/h ou mph.
- Menu em português ou inglês, seguindo o idioma do Kerosene.
- Aparece ao entrar num veículo e some a pé e na pausa.

## Requisitos

- **Kerosene 0.13.5 ou mais novo** (testado na 0.14.5-alpha)
- **GTA VI 1.0.2.1**. Em outra versão do jogo, o giro e a marcha não aparecem.
- Testado no **Vodka**. Em outros emuladores que o Kerosene aceita, ainda não foi testado.

## Instalar

1. Instale o Kerosene e confirme que o menu dele abre no jogo.
2. Feche o jogo.
3. Baixe o zip em [Releases](https://github.com/seguundo/velocimetro-vice/releases/latest) e copie `VelocimetroVice.asi` para a pasta `mods`, ao lado do `Kerosene.asi`.
4. Abra o jogo e entre num veículo.

Para remover, feche o jogo e apague `VelocimetroVice.asi`.

## Configurar

No menu do Kerosene:

- **Complementos > Velocímetro Vice:** visual, cores, unidade e uma chave para cada recurso.
- **Configurações > HUD Widgets:** posição, tamanho e transparência.

## Compilar

Só precisa do [Zig](https://ziglang.org/download/) (usei o 0.17.1). Com `zig` no PATH, rode `compilar.bat`.

## Licença e créditos

Código sob licença [MIT](LICENSE). Usa a interface de complementos e partes do [Kerosene](https://github.com/ACDevkit/Kerosene), também MIT ([licença](LICENCA-Kerosene.txt)). O aviso de pausa usa endereços documentados pelo [GTA-VI-Minimap-Speedometer](https://github.com/nvianin/GTA-VI-Minimap-Speedometer) (MIT). Feito com ajuda do Claude Code.

Projeto de fã, sem ligação com a Rockstar Games, a Take-Two ou os autores do Kerosene.
