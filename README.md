# agent-esps3-display

Olhos de robô animados numa tela AMOLED redonda que mostram o estado de um agente de IA
(ocioso, aguardando você, processando, feliz, confuso) e eventos de monitoração (alvo fora do
ar, erro novo, alvo recuperado), com o nome do alvo na tela. O agente encontra a placa na rede
local por mDNS e troca o estado com uma chamada HTTP.

Inclui uma skill ([`skills/agent-display`](skills/agent-display/SKILL.md)) para que qualquer
agente compatível com o formato Agent Skills (Claude Code, Hermes Agent etc.) reflita o próprio
status na tela durante o trabalho.

## Hardware

- **Waveshare ESP32-S3-Touch-AMOLED-1.43**: tela redonda AMOLED 466x466 (QSPI), touch FT3168
- ESP32-S3R8, 16 MB de flash, 8 MB de PSRAM
- O controlador da tela (CO5300 ou SH8601, depende do lote) é detectado sozinho no boot
- Cabo USB-C **de dados** (cabos só de carga não aparecem como porta serial)

## Início rápido

### 1. Conectar a placa

Ligue por USB. Ela aparece como **USB Serial/JTAG** (VID `303A`, PID `1001`); no Windows vira uma
porta `COMx`. Se não aparecer nada, troque o cabo.

### 2. Configurar o Wi-Fi

```bash
cp src/olhos/wifi_secrets.example.h src/olhos/wifi_secrets.h
```

Edite `src/olhos/wifi_secrets.h` e preencha `WIFI_SSID` e `WIFI_PASS`. Use uma rede **2,4 GHz**
(o ESP32-S3 não conecta em 5 GHz). Opcionalmente defina `HOSTNAME` para mudar o nome na rede
(padrão `olhos` → `http://olhos.local`).

`wifi_secrets.h` está no `.gitignore`. Sem esse arquivo o firmware compila normalmente, só que
sem rede (modo demonstração, veja abaixo).

### 3. Compilar e gravar

Requer [PlatformIO](https://platformio.org/) (CLI ou extensão do VS Code). O `platformio.ini` usa a
plataforma [pioarduino](https://github.com/pioarduino/platform-espressif32) (Arduino-ESP32 3.x).

```bash
pio run -e olhos -t upload
pio device monitor -b 115200
```

Se o comando `pio` não estiver no PATH, use `python -m platformio run -e olhos -t upload`.

> **`core_dir = C:/pio`**: o `platformio.ini` aponta a pasta do PlatformIO para um caminho curto
> porque o framework tem arquivos que estouram o limite de 260 caracteres de caminho do Windows.
> Em Linux/macOS (ou em outro PC Windows) remova essa linha ou ajuste para um caminho que exista.

Ambientes:

| Ambiente   | O que faz |
|------------|-----------|
| `olhos`    | Firmware principal (padrão) |
| `teste_hw` | Teste de bancada: barras de cor, detecção do controlador, desenho com o dedo |

### 4. Verificar

No monitor serial, depois de conectar, aparece algo como:

```
Wi-Fi: IP 192.168.0.42  -55 dBm
Wi-Fi: http://olhos.local
API: http://olhos.local/estado  (ou http://192.168.0.42/estado)
```

Na tela: um ícone de Wi-Fi e um log de 3 linhas embaixo dos olhos. Ao conectar, o ícone fica
verde, os olhos ficam felizes por ~2,5 s, o log mostra o IP e `http://olhos.local`, e o painel
some depois de ~7 s. Se a conexão cair, o ícone fica laranja e o log mostra o motivo
(ex.: "senha errada?", "rede nao encontrada").

Teste pela rede:

```bash
curl http://olhos.local/estado
```

### Sem Wi-Fi (modo demonstração)

Sem `wifi_secrets.h`, os olhos passam sozinhos pelos estados a cada 7 s. Com Wi-Fi configurado a
troca automática começa desligada: quem manda é o agente.

Em qualquer modo:

- **Toque na tela**: pula para o próximo estado (ou para o próximo agente, se houver mais de um), ou volta do relógio para os olhos
- **Deslize do topo para baixo**: abre os ajustes de brilho, relógio e orientação
- **Serial (115200)**: digite o nome do estado (ou `1`..`8`), opcionalmente seguido do nome do
  alvo (`fora_do_ar api.exemplo.com`), ou `auto` (liga/desliga a troca automática) e Enter.
  `@hermes-agent/marketing processando` identifica o agente

## API HTTP

Servidor na porta 80, **sem autenticação**. O estado é aceito também como `1`..`8` ou pelo nome
do evento de monitoração (`monitoring.target.down`, `monitoring.errors.new`,
`monitoring.target.recovered`).

| Método e rota | Corpo / parâmetro | Resposta |
|---|---|---|
| `GET /` | | Página de configuração |
| `GET /ajuda` | | Ajuda em texto puro |
| `GET /estado` | | `{"agentes":[...],"estado":"ocioso","alvo":"","harness":"","agente":"","estados":[...]}` |
| `POST /estado` | `{"estado":"processando"}` ou `{"estado":"fora_do_ar","alvo":"api.exemplo.com"}`, com `Content-Type: application/json` | 200 com os mesmos campos do GET e `"ok":true`, referentes a quem enviou |
| `GET /estado?set=feliz&alvo=x&harness=claude&agente=default` | | Igual ao POST (atalho para o navegador) |
| `POST /imagem` | JPEG no corpo, `Content-Type: image/jpeg`, cabeçalho opcional `X-Segundos: 8` | 200 `{"ok":true,"imagem":"466x466","segundos":8.0}` |
| `GET /configuracoes` | | Ajustes atuais e diagnóstico de relógio e rotação |
| `POST /configuracoes` | Objeto JSON com os campos a alterar | Ajustes após salvar; **400** se inválidos |

Estado desconhecido → **400** `{"ok":false,"erro":"estado desconhecido: x"}`.

### Vários agentes

Os campos opcionais `harness` e `agente` dizem quem está falando:

```bash
curl -X POST http://olhos.local/estado -H 'Content-Type: application/json' \
  -d '{"estado":"processando","harness":"hermes-agent","agente":"marketing"}'
```

| `harness` | Rosto |
|---|---|
| `claude` (ou `claude-code`) | Clawd, o mascote em pixels |
| `hermes-agent` (ou `hermes`) | A personagem com fones do Hermes Agent |
| qualquer outro, ou nenhum | Os olhos de robô |

O ajuste `animacao: "padrao"` mostra os olhos de robô para todos.

O nome do agente aparece embaixo do rosto; sem ele, aparece o harness, se não tiver rosto próprio.
Os dois campos têm até 24 caracteres e perdem os acentos.

Com mais de um agente, eles se revezam a cada 6 s, com um pontinho para cada um embaixo. Enquanto
algum trabalha, espera ou está em alerta, quem está `feliz` ou `ocioso` aparece uma vez e sai do
rodízio; o toque ainda passa por todos. Quem envia
um estado aparece na hora, mas `erro` e `recuperado` terminam a animação antes de dar a vez. Um
agente sai após 30 minutos sem enviar nada, a menos que esteja em `fora_do_ar`. Cabem 8: o nono
substitui o que está quieto há mais tempo. A lista não sobrevive a uma reinicialização da placa.

As propostas de rosto estão em [`previews/agentes.html`](previews/agentes.html).

### Ajustes do display

Abra **http://olhos.local** no navegador do celular ou do computador para ajustar animação, brilho,
relógio e rotação. Cada mudança é salva na hora. A página vem do próprio display e não precisa de
internet. Se o nome não abrir, use o IP que aparece na tela ao conectar.

Em **Animação**, escolha entre o rosto próprio de cada agente e os olhos de robô para todos. Com os
olhos para todos, o nome do agente e o rodízio continuam. Essa opção fica só na página e na API; as
outras também estão no painel de toque.

Deslize do topo para baixo para abrir **Brilho**. Deslize para a esquerda para ir a **Relógio**, **Rotação** e **Bateria**, ou para a direita para voltar uma página. Na página Brilho, arraste fora da barra para navegar. Na página Relógio, os botões `−30`, `−1`, `+1`, `+30` ajustam os segundos até o protetor aparecer.

Toque no nome do mostrador para alternar entre **Digital**, **Analógico** e **Híbrido**.
O Híbrido, inspirado em *De Volta para o Futuro*, mostra a hora em vermelho, a data em verde
o estado do agente e o Wi-Fi em âmbar e a carga da bateria (vermelho abaixo de 10%, laranja
abaixo de 40%, verde a partir daí). Veja a [imagem comparativa](previews/mostradores.png)
ou abra a [prévia com hora ao vivo](previews/mostradores.html) no navegador.

A página **Bateria** mostra a carga estimada pela tensão, a temperatura do chip e se há um
computador ligado no USB. A placa não liga o carregador a nenhum pino, então um carregador de
tomada não é detectado; carregando (ou sem bateria, no USB) a porcentagem aparece alta.

O **X** ou 15 segundos sem tocar fecham os ajustes e retornam aos olhos. O tempo do protetor de tela começa a contar depois que o painel fecha. Os mesmos ajustes são acessíveis via API e persistem após reiniciar.

```bash
curl http://olhos.local/configuracoes
curl -X POST http://olhos.local/configuracoes -H 'Content-Type: application/json' \
  -d '{"relogio":true,"estilo_relogio":"hibrido"}'
```

| Campo | Valores | Padrão |
|---|---|---|
| `brilho` | 1–100% | 100 |
| `relogio` | `true` / `false` | `false` |
| `estilo_relogio` | `"digital"` (24 h), `"analogico"` (hora e minuto) ou `"hibrido"` (hora, data e status) | `"digital"` |
| `inatividade_segundos` | 1–3600 s antes de o relógio aparecer | 60 |
| `rotacao` | 0, 90, 180, 270 (graus) ou `"auto"` | 0 |
| `animacao` | `"por_agente"` (rosto conforme o `harness`) ou `"padrao"` (olhos de robô para todos) | `"por_agente"` |

As respostas também incluem `rotacao_atual`, `rotacao_auto_disponivel`, `hora_sincronizada` e `relogio_visivel` (somente leitura). Campos inválidos não alteram nenhum ajuste. Se o acelerômetro não responder ao ligar, o modo automático não pode ser selecionado pela tela e a API responde **503**; a rotação manual continua disponível. O modo automático espera a inclinação se estabilizar e mantém o ângulo com a tela deitada. Olhos, imagens, relógio, painel e toque giram juntos.

O relógio aguarda a sincronização de horário pela rede (NTP). O fuso padrão é Fortaleza (UTC−3); pode ser alterado via `DISPLAY_TZ` no arquivo local `wifi_secrets.h` com um fuso POSIX. Toques e comandos de estado encerram a exibição do relógio. Imagens temporárias e alertas de monitoração têm prioridade.

### Teste do acelerômetro

Com os olhos ou o relógio visível, sacuda firmemente o display de um lado para o outro por cerca de um segundo. Pegar ou reposicionar a placa não deve disparar o efeito. Os olhos ficam tontos, com estrelas girando por 15 segundos, e depois a exibição normal volta. Funciona também com rotação manual e não interrompe alertas, imagens ou o painel de ajustes.

Para conferir a leitura do sensor, envie `acel` e Enter no monitor serial a 115200 baud: o firmware imprime a aceleração dos três eixos em g. O comando `bateria` imprime a tensão, a carga estimada, o USB e a temperatura do chip. A serial também registra quando detecta uma sacudida.

Os testes de lógica podem ser avaliados sem a placa: `g++ -std=c++17 -fsyntax-only tests/*.cpp`. Os clientes da skill têm testes próprios: `python -m unittest tests/test_display_cli.py`.

### Nome do alvo

O campo opcional `alvo` (qualquer estado) aparece embaixo dos olhos, na cor da animação.
Até 16 caracteres em letra grande, até ~25 em letra menor; acima disso é cortado e termina em
`..`. Letras acentuadas aparecem sem acento; outros caracteres não ASCII viram `?`. A tela mostra
um alvo por agente: o último que ele enviou. Um novo estado sem `alvo` limpa o nome.

### Imagem

`POST /imagem` mostra uma imagem no lugar dos olhos por `X-Segundos` segundos (0,5 a 120,
padrão 5), ou até outra ação tomar o lugar: um novo estado, outra imagem ou um toque na tela.
Ao expirar, o display volta aos olhos ou exibe o relógio se o protetor estiver ligado e o tempo de inatividade já tiver passado.

- Formato: JPEG **baseline** (não progressivo), até 512 KB. O ideal é 466x466.
- Imagens maiores são reduzidas por 1/2, 1/4 ou 1/8 até preencher a tela redonda, e as bordas
  são cortadas: deixe o assunto no centro.
- A duração vai no cabeçalho porque, com corpo binário, o servidor não lê a query string.
- `skills/agent-display/scripts/display.py imagem <arquivo> [segundos]` converte qualquer formato
  (PNG, WebP, JPEG progressivo) e ajusta para 466x466 se o Pillow estiver instalado.

Erros: **400** se não for JPEG baseline ou o corpo vier vazio, **413** acima de 512 KB.

Qualquer comando válido pela rede desliga a troca automática.

Envie sempre JSON com `Content-Type: application/json`; é a forma confiável.

### Exemplos (bash / curl)

```bash
curl http://olhos.local/estado
curl -X POST http://olhos.local/estado -H 'Content-Type: application/json' -d '{"estado":"processando"}'
curl 'http://olhos.local/estado?set=confuso'
curl -X POST http://olhos.local/estado -H 'Content-Type: application/json' -d '{"estado":"monitoring.target.down","alvo":"api.exemplo.com"}'
curl -X POST http://olhos.local/imagem -H 'Content-Type: image/jpeg' -H 'X-Segundos: 8' --data-binary @foto.jpg
```

### Exemplos (PowerShell)

```powershell
Invoke-RestMethod http://olhos.local/estado
Invoke-RestMethod -Method Post -Uri http://olhos.local/estado -ContentType 'application/json' -Body '{"estado":"processando"}'
Invoke-RestMethod 'http://olhos.local/estado?set=feliz'
Invoke-RestMethod -Method Post -Uri http://olhos.local/imagem -ContentType 'image/jpeg' -Headers @{ 'X-Segundos' = '8' } -InFile foto.jpg
```

## Descoberta na rede

- **mDNS**: `olhos.local` (ou `<HOSTNAME>.local`)
- **DNS-SD**: serviço `_olhos._tcp`, porta 80 (também anunciado como `_http._tcp`)

  ```bash
  avahi-browse -rt _olhos._tcp      # Linux
  dns-sd -B _olhos._tcp             # macOS / Windows com Bonjour
  ```

- **Fallback**: se `.local` não resolver, use o IP mostrado na serial e na tela ao conectar
  (ex.: `http://192.168.0.42/estado`). Vale reservar o IP no DHCP do roteador.

## Estados

| Estado | Visual | Significado | Quando o agente usa |
|---|---|---|---|
| `ocioso` | Olhos normais, piscando e olhando em volta | Parado | Sem tarefa, fim da sessão |
| `aguardando` | Sobrancelhas erguidas, olhos maiores, cabeça inclinada | Esperando você | Fez uma pergunta, pede aprovação ou entrada |
| `processando` | Olhos semicerrados + anel girando | Trabalhando | Começou uma tarefa, rodando ferramentas, pensando |
| `feliz` | Olhos em arco, pulando | Deu certo | Tarefa concluída com sucesso |
| `confuso` | Olhos desiguais, balançando | Problema | Erro, bloqueio, incerteza, testes falhando |

### Monitoração

| Evento | Estado | Visual | Duração |
|---|---|---|---|
| `monitoring.target.down` | `fora_do_ar` | Susto (olhos arregalam, tremem e piscam em branco), viram um X vermelho e "caem"; anel vermelho pulsando como alarme e seta ▼ no topo | Fica até chegar outro estado |
| `monitoring.errors.new` | `erro` | Falha de imagem (glitch), olhos âmbar franzidos com sobrancelhas em V, "!" piscando | ~3 s, depois volta ao estado anterior (com o alvo anterior) |
| `monitoring.target.recovered` | `recuperado` | Anel verde se fecha em volta da tela, o X vira olhos felizes quicando, com brilhos | ~4 s, depois `ocioso` |

Assim um `erro` passageiro não esconde um alvo que continua fora do ar. Os previews das três
animações estão em [`previews/monitoracao.html`](previews/monitoracao.html) (abra no navegador).

## Para agentes de IA

A skill em [`skills/agent-display/`](skills/agent-display/SKILL.md) ensina o agente a:

1. verificar uma vez por sessão se a tela responde (timeout de ~5 s, porque resolver `.local`
   pode levar alguns segundos) e guardar o IP resolvido;
2. se não responder, ignorar a tela em silêncio (nunca atrapalha a tarefa);
3. trocar o estado só nas transições (começou, perguntou, terminou, falhou), direto pelo IP,
   com timeout de 2 s.

Ela inclui `scripts/display.py` (só biblioteca padrão do Python) e `scripts/display.sh` (curl).
A URL pode ser trocada com a variável de ambiente `AGENT_DISPLAY_URL` (padrão `http://olhos.local`).
Os scripts guardam o IP em `<pasta temporária>/agent-display.ip` e resolvem o nome de novo se a
chamada falhar. Com IP fixo, `AGENT_DISPLAY_URL=http://192.168.0.42` evita o mDNS de vez.

### Instalar no Claude Code

```bash
git clone https://github.com/misaelssantos/agent-esps3-display.git
# para todos os projetos:
cp -r agent-esps3-display/skills/agent-display ~/.claude/skills/
# ou só para um projeto:
cp -r agent-esps3-display/skills/agent-display <projeto>/.claude/skills/
```

No Windows (PowerShell): `Copy-Item -Recurse agent-esps3-display\skills\agent-display $HOME\.claude\skills\`.
Para receber atualizações com `git pull`, crie um link simbólico em vez de copiar
(`ln -s "$PWD/agent-esps3-display/skills/agent-display" ~/.claude/skills/agent-display`).

### Instalar no Hermes Agent

O Hermes (Nous Research) também lê skills no formato Agent Skills (pastas com `SKILL.md`).
Copie ou crie um link da pasta para o diretório de skills do Hermes, normalmente
`~/.hermes/skills/`:

```bash
cp -r agent-esps3-display/skills/agent-display ~/.hermes/skills/
```

Confira na documentação do Hermes se o caminho mudou na sua versão.

### Outros agentes

Qualquer agente que consiga fazer uma requisição HTTP serve: basta seguir o `SKILL.md` ou chamar
`python skills/agent-display/scripts/display.py processando`.

## Estrutura do projeto

```
platformio.ini                  ambientes olhos e teste_hw
src/olhos/main.cpp              animação, estados, touch, comandos pela serial
src/olhos/agents.h              agentes e rodízio
src/olhos/desenho.h             formas básicas e texto
src/olhos/rosto*.h              rostos próprios (Clawd e a personagem de fones)
src/olhos/json_text.h           leitor de textos JSON
src/olhos/rede.cpp, rede.h      Wi-Fi, mDNS/DNS-SD, servidor HTTP
src/olhos/wifi_secrets.example.h  modelo das credenciais (copie para wifi_secrets.h)
src/teste_hw/main.cpp           teste de bancada da tela e do touch
lib/waveshare_amoled/           inicialização da placa e driver da tela (código de terceiros)
skills/agent-display/           skill para agentes de IA (SKILL.md + scripts)
previews/monitoracao.html       preview no navegador das animações de monitoração
previews/agentes.html           propostas de rosto por agente
tests/                          testes que rodam sem a placa
previews/mostradores.html       preview no navegador das opções de mostrador
```

## Segurança

- A API **não tem autenticação**: qualquer um na mesma rede pode trocar o estado. Use só em rede
  local confiável e não exponha a porta 80 para a internet.
- As credenciais do Wi-Fi ficam em `wifi_secrets.h` (fora do git) e são gravadas no firmware em
  texto puro. Não compartilhe o binário compilado.
- O `platformio.ini` fixa a plataforma pioarduino na versão `61.04.00` (Arduino-ESP32 4.0.0,
  ESP-IDF 6.1.1) em vez do canal `stable`, que muda sem aviso. Para atualizar, leia as notas da
  versão nova, troque o número na URL e confira o sha256 do zip baixado.

## Problemas comuns

| Sintoma | Causa provável / solução |
|---|---|
| Nenhuma porta serial aparece | Cabo só de carga: use um cabo USB de dados |
| Upload não começa | Segure BOOT, aperte e solte RESET, solte BOOT e tente de novo |
| Log mostra "rede nao encontrada" | Rede 5 GHz ou SSID errado: o ESP32-S3 só usa 2,4 GHz |
| Log mostra "senha errada?" / "handshake falhou" | Confira `WIFI_PASS` |
| `olhos.local` não resolve | Algumas redes (e Windows sem Bonjour, VPNs, redes de visitante) bloqueiam mDNS: use o IP da serial/tela |
| Chamadas por `olhos.local` lentas (até ~3 s) | Resolver mDNS no Windows varia por chamada: use o IP (`AGENT_DISPLAY_URL=http://<ip>`) |
| Erro de caminho longo no Windows ao compilar | Mantenha `core_dir` num caminho curto (ex.: `C:/pio`) |
| Rosto de lado | Ajuste a rotação no painel de Ajustes ou em `POST /configuracoes` |
| Relógio ainda não apareceu | Confira `hora_sincronizada` em `GET /configuracoes`, o tempo de inatividade e se há um alerta ativo |

## Créditos e licença

- `lib/waveshare_amoled/` contém código adaptado dos exemplos oficiais da
  [Waveshare](https://www.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.43) para esta placa
  (pinagem, leitura do ID da tela) e o driver `esp_lcd_sh8601` da Espressif, distribuídos sob a
  licença **Apache-2.0**. Os avisos de copyright originais foram mantidos nos arquivos.
- Para o restante do projeto, veja o arquivo `LICENSE` (se ainda não existir, nenhuma licença foi definida).
