# Rostos por agente e rodízio

Data: 2026-12-23. Situação: aguardando aprovação.

## Objetivo

O display mostra o estado de agentes de IA, mas não diz qual agente está falando, e só guarda o último comando. Esta evolução permite que cada agente se identifique, dá rosto próprio ao Claude e ao Hermes e reveza os agentes na tela quando há mais de um.

**Fora do escopo:** rostos para outros harnesses, ordem por urgência, tela dividida, autenticação, guardar os agentes depois de reiniciar a placa.

**Seria um fracasso se:** um cliente antigo parasse de funcionar ou mudasse de aparência; as animações novas ficassem travadas na placa.

## Decisões do usuário

- Identificação por dois atributos opcionais: harness e nome do agente.
- Claude usa o **Clawd** (proposta B) e Hermes usa a **Garota dos fones** (proposta C), nos oito estados.
- Harness sem rosto próprio usa os olhos atuais.
- Vários agentes: **rodízio**.

A referência visual é [previews/agentes.html](../../../previews/agentes.html): funções `clawd`, `nous` e `mood`.

O restante deste documento são propostas, para confirmar na aprovação.

## Abordagens consideradas

| Abordagem | Prós e contras |
|---|---|
| Mais urgente na frente | Destaca quem precisa do usuário; exige regras de prioridade |
| **Rodízio (escolhida)** | Todos aparecem e a regra é simples; um "aguardando" pode não estar na tela na hora em que se olha |
| Tela dividida | Todos juntos; perde a leitura de longe |

Para reduzir a desvantagem do rodízio, quem envia um comando aparece na hora.

## API

`POST /estado` aceita dois campos novos, ambos opcionais:

```json
{"estado":"processando","alvo":"","harness":"hermes-agent","agente":"marketing"}
```

- O atalho `GET /estado?set=...` e o envio por formulário aceitam `harness` e `agente`.
- `harness`: sem espaços nas pontas, em minúsculas, até 24 caracteres. `claude-code` equivale a `claude`, e `hermes` equivale a `hermes-agent`.
- `agente`: até 24 caracteres, com a mesma remoção de acentos do `alvo`. Maiúsculas são preservadas.
- Valores longos são cortados. Um harness desconhecido nunca gera erro.
- O par `harness` + `agente` identifica o agente. Sem os dois campos, o comando pertence ao **agente anônimo**.

`GET /estado` mantém `estado`, `alvo` e `estados`, referentes ao agente na tela, e ganha `harness`, `agente` e a lista `agentes`:

```json
{"agentes":[{"harness":"claude","agente":"default","estado":"feliz","alvo":""}],
 "estado":"feliz","alvo":"","harness":"claude","agente":"default","estados":["ocioso","..."]}
```

- `agentes` vem primeiro porque o `display.sh` já instalado lê a última ocorrência de `"estado"`.
- A resposta do `POST` traz nos campos principais o agente que enviou o comando, mesmo que ele ainda não esteja na tela.

Duas correções necessárias no leitor de JSON:
- Reconhecer uma chave só quando ela for seguida de `:`. Hoje `{"agente":"alvo"}` seria confundido com o campo `alvo`.
- Decodificar `\uXXXX`, que o `display.py` envia para letras acentuadas.

Na serial, para testes: `@hermes-agent/marketing processando`. Sem o prefixo, o comando pertence ao agente anônimo.

## Rodízio

- Cada agente fica 6 s na tela, na ordem em que chegou. Enquanto algum não estiver `feliz` nem `ocioso`, só esses se revezam; quem terminou aparece uma vez e sai da vez. Sem ninguém ocupado, todos participam. O toque passa por todos. (Alterado após o uso: antes, todos participavam sempre.)
- Um comando novo coloca o agente na tela imediatamente, e o rodízio continua a partir dele.
- `erro` e `recuperado` terminam a animação antes da troca. Comandos de outros agentes que chegarem nesse intervalo entram em seguida, na ordem de chegada. Um comando do próprio agente substitui a animação na hora.
- O tempo de `erro` e `recuperado` só conta com o agente na tela. Ao fim, `erro` volta ao estado anterior **daquele agente**, e `recuperado` vai para `ocioso`.
- `fora_do_ar` participa do rodízio normalmente. O susto de entrada só aparece na primeira vez.
- O rodízio pausa com imagem, ajustes, relógio, toque ou sacudida na tela.
- **Toque:** com mais de um agente, mostra o próximo. Com um só, passa ao próximo estado, como hoje.
- **Saída:** o agente sai após 30 min sem enviar comandos, exceto em `fora_do_ar`. O último restante nunca sai. Um agente que passar disso em uma tarefa longa volta no próximo comando.
- **Limite:** 8 agentes. Ao chegar o nono, sai o que está há mais tempo sem enviar comandos.
- O estado inicial da placa não conta como agente: o primeiro comando o substitui.
- Com um único agente, anônimo ou não, não há rodízio nem pontinhos.

### Efeito nas outras telas

- O relógio só entra pela inatividade atual, contada desde o último comando ou toque. A troca do rodízio não conta como atividade.
- O relógio não entra enquanto algum agente estiver em `fora_do_ar` ou houver alerta passageiro pendente.
- O campo "AGENTE" do relógio híbrido mostra o agente que estava na tela.
- A comemoração de Wi-Fi conectado e a sacudida usam os olhos atuais por cima de qualquer rosto, sem alterar o estado dos agentes.
- A troca automática de estados, usada sem Wi-Fi, só atua com no máximo um agente.

## Tela

- O nome do agente aparece embaixo do rosto, em tamanho 2: no topo 366 ou, se houver `alvo`, em 376, abaixo dele.
- Sem `agente`, mas com um harness sem rosto próprio (`kiro`), aparece o nome do harness.
- Com dois ou mais agentes, há um pontinho para cada um em y = 402, na cor do harness: coral para Claude, ouro para Hermes, azul para os demais. O do agente na tela fica aceso, e os outros ficam escuros.
- A troca entre rostos diferentes é direta. Entre dois agentes com os olhos atuais, vale a transição suave que já existe.
- Vermelho, âmbar, verde, anéis e brilhos têm o mesmo significado em todos os rostos.

## Código

| Arquivo | Papel |
|---|---|
| `src/olhos/agents.h` (novo) | Lista de agentes, rodízio, validade e estados passageiros. Lógica pura: recebe o tempo como parâmetro e não usa Arduino, como `display_settings.h` |
| `src/olhos/desenho.h` (novo) | Formas básicas hoje em `main.cpp`, movidas sem mudar o comportamento |
| `src/olhos/rosto_clawd.h`, `rosto_hermes.h` (novos) | Um rosto cada: recebe estado e tempo e desenha uma faixa |
| `src/olhos/main.cpp` | Escolhe o rosto pelo harness e liga as partes |
| `src/olhos/rede.cpp`, `rede.h` | Campos novos e leitor de JSON |
| `skills/agent-display/` | Opções `--harness` e `--agente`, com os padrões `AGENT_DISPLAY_HARNESS` e `AGENT_DISPLAY_AGENT`, em `display.py` e `display.sh`; instruções no `SKILL.md` para o agente se identificar |
| `README.md` | API e rodízio |

O motor atual só clareia pixels (`blend_max`). Os rostos novos têm traços escuros sobre áreas claras, então `desenho.h` ganha uma variante que sobrescreve o pixel. A forma de desenhar o cabelo e o rosto da personagem fica a critério de quem implementar.

## Verificação

- **Sem a placa:** testes de `agents.h` para agente anônimo, ordem do rodízio, comando durante `erro`, retorno do `erro` por agente, validade de 30 min, nono agente e volta do contador de milissegundos.
- **Compatibilidade:** os scripts atuais da skill, sem alteração, funcionam com o firmware novo e mostram os olhos atuais.
- **Na placa:** os 16 estados novos comparados com o preview; três agentes em rodízio; nomes com acento; rotação de tela em 90 graus.
- **Fluidez:** medir os quadros por segundo dos olhos atuais e dos rostos novos pelo log serial. Meta de pelo menos 25. Se a Garota dos fones ficar abaixo, simplificar primeiro a inclinação da cabeça e mostrar o resultado ao usuário antes de cortar outros detalhes.

## Ordem de entrega

1. Identificação, lista de agentes e rodízio, com os olhos atuais.
2. Clawd.
3. Garota dos fones.
4. Skill e README.
