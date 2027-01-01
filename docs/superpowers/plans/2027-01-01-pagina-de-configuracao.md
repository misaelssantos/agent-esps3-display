# Página web de configuração: plano

**Spec:** [design](../specs/2027-01-01-pagina-de-configuracao-design.md)

## Tarefas

- [x] **Ajuste `animacao`** (`display_settings.h`, `tests/test_display_settings.cpp`): campo
  `Settings::default_face` (bool, `false`), bit 25 em `pack`/`unpack`, `parse_settings` aceita
  `"por_agente"` e `"padrao"`. Testes: ida e volta, registro antigo `0x300ca0` lê `false`,
  valor inválido não altera nada, bit 26 continua inválido.
- [x] **Rosto** (`main.cpp`): `shown_face(harness)` no lugar de `face_for` no desenho, nas cores e no nome.
- [x] **Página** (`pagina.h`, `rede.cpp`): `GET /` devolve a página, `GET /ajuda` o texto,
  `GET /configuracoes` inclui `animacao`.
- [x] **Documentação**: README e skill `agent-display`.
- [x] **Verificação**: testes, compilação `olhos`, página no navegador com API simulada.

## Atenção

- Falha ou demora ao salvar: a página volta ao último valor confirmado.
- Mudanças rápidas em sequência: enviadas em ordem, sem a resposta antiga desfazer a nova.
- Tempo vazio ou fora de 1–3600: não é enviado.
- Sem acelerômetro: **Auto** desabilitado.
- Ajuste mudado no painel de toque: a página relê ao voltar ao primeiro plano.
