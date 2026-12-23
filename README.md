# Velocímetro Vice

Velocímetro para GTA VI com velocidade, giro do motor e marcha, em três visuais para escolher.

> **Precisa do [Kerosene](https://github.com/ACDevkit/Kerosene).** Este mod é um complemento dele e não funciona sozinho.

**[Baixar a versão mais recente](https://github.com/seguundo/velocimetro-vice/releases/latest)** · [English](#english)

![Os três visuais: Painel Clássico, Digital Anos 80 e Minimalista](visuais.png)

*Imagem ilustrativa: os mostradores são os do mod, sobre um cenário simulado.*

## Visuais

| Visual | Como é |
|---|---|
| **Painel Clássico** (padrão) | Dois relógios com ponteiro: velocidade no grande, giro e marcha no pequeno |
| **Digital Anos 80** | Barras de giro subindo e números de display, como nos carros da época |
| **Minimalista** | Sem fundo: número grande, marcha e uma barra fina de giro |

- O giro fica vermelho perto do corte de cada carro.
- km/h ou mph.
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

- **Complementos > Velocímetro Vice:** visual, unidade, ligar e desligar o giro e a marcha.
- **Configurações > HUD Widgets:** posição, tamanho e transparência.

## Compilar

Só precisa do [Zig](https://ziglang.org/download/) (usei o 0.17.1). Com `zig` no PATH, rode `compilar.bat`.

---

## English

A speedometer for GTA VI with speed, RPM and gear, in three looks: **Painel Clássico** (two analog dials, the default), **Digital Anos 80** (80s digital dash) and **Minimalista** (no background).

> **Requires [Kerosene](https://github.com/ACDevkit/Kerosene) 0.13.5 or newer.** This is a Kerosene addon and does nothing on its own.

- **Install:** close the game, then copy `VelocimetroVice.asi` from the [latest release](https://github.com/seguundo/velocimetro-vice/releases/latest) into the `mods` folder, next to `Kerosene.asi`.
- **Settings:** Kerosene menu > Addons > Velocímetro Vice. *Visual* picks the look, *Unidade* switches km/h and mph. The menu is in Portuguese.
- **Position, size, opacity:** Settings > HUD Widgets.
- **Compatibility:** tested on Vodka with GTA VI 1.0.2.1. RPM and gear only show on that game version.

## Licença e créditos

Código sob licença [MIT](LICENSE). Usa a interface de complementos e partes do [Kerosene](https://github.com/ACDevkit/Kerosene), também MIT ([licença](LICENCA-Kerosene.txt)). Feito com ajuda do Claude Code.

Projeto de fã, sem ligação com a Rockstar Games, a Take-Two ou os autores do Kerosene.
