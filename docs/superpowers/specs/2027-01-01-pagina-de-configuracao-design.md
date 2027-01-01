# Página web de configuração e escolha da animação

Aprovado em 2027-01-01.

## Intenção

Ajustar o display pelo navegador (celular ou computador), sem `curl` nem o painel de toque, e
poder usar a mesma animação para todos os agentes, ignorando o `harness` informado.

## Desenho

- `GET /` devolve a página, gravada no firmware, sem arquivos externos. A ajuda em texto vai para `/ajuda`.
- A página usa `GET` e `POST /configuracoes`. Cada mudança é salva na hora; se falhar, mostra o
  erro e volta ao valor anterior.
- Novo campo `animacao`: `"por_agente"` (padrão, como hoje) ou `"padrao"`. Persiste no bit 25 do
  registro `v1`, que os registros antigos deixam zerado: os ajustes salvos continuam valendo.
- Em `"padrao"`, olhos e cores são iguais para todos. Nome do agente e rodízio continuam; sem
  nome, aparece o harness.

## Fora do escopo

Opção nova no painel de toque; senha (a API inteira já é aberta na rede local).

## Alternativas

- **Página no firmware (escolhida):** uma gravação só, mesma origem da API.
- **LittleFS:** exigiria gravar uma segunda imagem na placa.
- **HTML fora da placa:** exigiria liberar CORS na API.
