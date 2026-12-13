# Postmortem Técnico: Integração Nextendo Online no PokeV-Recomp

**Data de encerramento e registro:** 2026-12-12  
**Repositório:** `didslima/PokeV-Recomp`  
**Base técnica documentada:** `origin/main` (`a6472dc5`, pós-`v0.17.0` e PRs #146, #147, #148)  
**Motivo da descontinuação:** Encerramento permanente das atividades do serviço externo **Nextendo**.

> **Nota de rigor técnico e segurança:** Este documento separa estritamente (a) fatos comprovados em execução real, (b) comportamento validado apenas em testes unitários/loopback ou análise estática, e (c) cenários não validados ou hipóteses abertas. Nenhuma credencial, token OAuth, JWT, chave privada, UID pessoal ou endereço IP residencial é registrado aqui.

---

## 1. Objetivo e Motivação do Projeto

Quando o PokeV-Recomp atingiu execução jogável offline de **Pokémon Violet 4.0.0** (`01008F6008C5E000`, Build ID `709BFD6611529864`), todas as chamadas de rede do executável original do Nintendo Switch (`main`, `sdk`, `subsdk0`) retornavam stubs genéricos ou falhas imediatas, bloqueando qualquer saída do modo offline no Poké Portal.

O objetivo da frente **Nextendo Online** foi avaliar e implementar a infraestrutura de sistema do Horizon OS necessária para conectar Pokémon Scarlet & Violet 4.0.0 ao backend comunitário Nextendo **sem modificar o código recompilado do jogo** (`GAMELIB_ID` preservado) e mantendo o **modo offline como padrão** (`net_enabled = 0`).

Com o encerramento permanente do Nextendo, os componentes exclusivos desse serviço foram removidos para evitar código morto, falhas de CI/release contra endpoints inexistentes e opções quebradas no Launcher — preservando-se integralmente a infraestrutura genérica do Horizon OS, melhorias de sistema/CI e todo o conhecimento técnico produzido.

---

## 2. Arquitetura Geral

A integração foi construída como uma pilha opt-in em cinco camadas dentro de um único processo (Launcher + Runtime):

```mermaid
flowchart TD
    L["Launcher (runtime/ui/launcher.mm)<br/>Aba Online (BETA) + OAuth2 PKCE + Play Gate"]
    M["Handoff em Memória<br/>nextendo_id_token.c + nextendo_experiment.c + nextendo_grpc_roots.c"]
    H["Horizon OS HLE (runtime/services/)<br/>acc:u0, nifm, nsd, ntc, sfdnsres, bsd:u/s, ssl, bcat, am, ldn:u, fsp-srv"]
    G["Jogo Recompilado (Pokémon Violet 4.0.0)<br/>OpenSSL embutido + gRPC C-core (NPLN/Gamesync) + PIA UDP"]
    S["Serviços Externos Nextendo (descontinuados)<br/>nextendo.network / nex.nextendo.network / sni-router / nncs"]

    L -- "Tokens apenas em RAM (nunca em disco)" --> M
    M --> H
    H --> G
    G -- "TCP/TLS/HTTP2 + UDP NAT/PIA" --> S
```

Decisões arquiteturais chave:
- **Zero alteração em `GAMELIB_SRCS`:** toda a pilha operou na camada de runtime/HLE, sem exigir recompilação de `lasgame.so`/`lasgame.dll`.
- **Opt-in e fail-closed:** com `net_enabled = 0`, nenhuma abertura de socket host, consulta DNS ou conexão TLS ocorria.
- **Isolamento de segredos:** tokens OAuth e `nex_token` eram mantidos apenas em memória e nunca gravados em `larecomp.ini` ou logs.

---

## 3. OAuth2 PKCE e Autenticação

- **Implementação:** `runtime/services/nextendo_auth.{c,h}` e `runtime/services/nextendo_id_token.{c,h}`.
- **Fluxo:**
  1. Geração de `code_verifier` e `code_challenge` (`S256`) e abertura do navegador do sistema.
  2. Servidor loopback efêmero em `127.0.0.1` capturando o `authorization_code`.
  3. Troca do código por token via HTTPS direto (OpenSSL TLS ≥ 1.2 com `SSL_VERIFY_PEER` e verificação estrita de hostname/SAN) em `POST /api/nex-token` e coleta da configuração em `GET /api/developers/network-config` (CA PEM, `server_host`, `nat_host`).
  4. Handoff em memória (`nextendo_auth_publish_to_runtime()`) de PID + `nex_token` + expiração para `acc:u0`, com renovação automática antes de expirar (`nextendo_id_token_ensure_fresh()`).
- **Endurecimento no Windows (Issue #105 / PR #107 / `v0.13.1`):**
  - OpenSSL empacotado no Windows ZIP não possuía bundle CA padrão, causando falha `TLS handshake or certificate verification failed` após login no navegador.
  - A PR #107 carregou explicitamente as stores `CurrentUser` e `LocalMachine` `ROOT` via `CertOpenStore(CERT_STORE_PROV_SYSTEM_W, ...)`, excluindo certificados presentes em `Disallowed` e aplicando validação de EKU (`szOID_PKIX_KP_SERVER_AUTH` / `szOID_ANY_ENHANCED_KEY_USAGE`).
  - **Validado em execução real** em **Linux**, **Windows 11** e **Windows 10** (confirmado pelo reporter da issue #105).

---

## 4. Play Gate

- **Implementação:** `nextendo_auth_check_launch_gate()` em `nextendo_auth.c` + integração na aba Play e aba Online de `runtime/ui/launcher.mm` (PRs #97 e #100).
- **Função:** quando o usuário ativava *Enable Nextendo Online (BETA)*, o botão **PLAY** ficava bloqueado até que a autenticação OAuth2 e o carregamento da configuração/CA estivessem concluídos, evitando que o jogo iniciasse em estado parcialmente configurado.
- **Revogação:** desligar o toggle fazia sign-out imediato, limpava o token em memória (`nextendo_id_token_clear()`), encerrava sockets ativos (`net_bsd_shutdown_all()`) e gravava `net_enabled = 0`.

---

## 5. Serviços Horizon Implementados

Para satisfazer o executável original de Pokémon Violet 4.0.0, foi implementado um conjunto encadeado de serviços Horizon OS HLE em `runtime/services/`:

- **`acc:u0` (`acc.c`):** fluxo assíncrono de `id_token` (`GetIdToken`), `GetAccountId`, `LoadNetworkServiceLicenseKindAsync` (`cmd 170` / `cmd 100`).
- **`nifm:*` (`nifm.c`):** ativação de requisição de rede e consulta de configuração IPv4 local (`GetCurrentIpConfigInfo`).
- **`nsd:u` (`nsd.c`):** expansão de ambiente (`%` → `lp1`), `GetEnvironmentIdentifier` e resolução de FQDNs Nintendo.
- **`ntc` (`ntc.c`):** política de relógio de rede (fornecendo UTC do host sob perfil `npln-reference`).
- **`sfdnsres` (`sfdnsres.c`):** resolução DNS com layout `HOS DNSSerializer` (`GetAddrInfo` `cmd 6`/`12` e `GetHostByName` `cmd 2`/`10`).
- **`bsd:u` / `bsd:s` / `bsdcfg` (`bsd.c`):** sockets TCP/UDP não-bloqueantes, `poll`, `select`, `fcntl`, `ioctl`, `recvmmsg`, `sendmmsg`, `eventfd` e tradução de `errno`/`sockaddr` FreeBSD/Switch.
- **`ssl` (`ssl.c`):** `ISslService`, `ISslContext` e `ISslConnection` sobre OpenSSL, com `SetOption`/`GetOption` (`cmd 22/23`), ALPN (`cmd 26/27`) e built-in CA.
- **`bcat:u/s/a/m` (`bcat.c`):** armazenamento local de delivery cache verificado por manifest/MD5 + sincronização assíncrona.
- **`am` (`am.c`):** suporte a `ErrorViewer` (`0xe`, com log numérico de `ApplicationErrorArg`) e `Web` (`0x13`).
- **`ldn:u` (`ldn.c`):** resposta limpa (`0x2CCB`/`0x40CB`) evitando `SIGSEGV` em `nn::ldn::Initialize()` no modo offline.
- **`fsp-srv cmd 202` (`fs.c`):** abertura de System Data Archive por Data ID com fallback sintético em memória para `NgWord2`.

---

## 6. BSD, SSL, DNS, NNCS e NIFM

- **DNS (`sfdnsres.c`):**
  - Implementou `GetAddrInfo` (`cmd 6`/`12`) e `GetHostByName` (`cmd 2`/`10` — este último corrigiu `unhandled cmd 10` que abortava Tera Raids com `ApplicationErrorCode 7`).
  - Redirecionava seletivamente domínios Nintendo (`*.t.npln.srv.nintendo.net`, `nncs1/nncs2-*.n.n.srv.nintendo.net`, `*.p.srv.nintendo.net`) para os endpoints de `network-config`.
- **NSD / SNI (`nsd.c` + `ssl.c`):**
  - O `sni-router` do Nextendo roteava pelo SNI Nintendo original e apresentava certificados com SAN `*.srv.nintendo.net`.
  - Corrigiu-se `nsd.c` para expandir `%` → `lp1` e preservar o FQDN Nintendo original, deixando o redirecionamento de IP exclusivamente para `sfdnsres.c` — eliminando `TLS hostname mismatch` (`2123-0207` / `0x19e7b`).
- **SSL ABI (`ssl.c`):**
  - Corrigiu-se o mapeamento incorreto de `IConnection`: `cmd 22/23` são `SetOption`/`GetOption` (`SslOptionType`), enquanto `cmd 26/27` são `SetNextAlpnProto`/`GetNextAlpnProto` (9.0.0+).
  - `ISslConnection cmd 17` (`SetSessionCacheMode`) permaneceu não implementado (`unhandled cmd 17`, retornando `result = 0` com `0x10` zerados).
- **gRPC embutido do jogo (`nextendo_grpc_roots.c` + `fs.c`):**
  - Análise estática confirmou que `main` embute sua própria pilha OpenSSL + gRPC C-core sobre `bsd:u`, lendo raízes via `GRPC_DEFAULT_SSL_ROOTS_FILE_PATH`. A CA do `network-config` era exposta via camada RomFS virtual em `data:/pokev_nextendo/grpc_roots.pem`.
- **NNCS (PR #103):**
  - Instrumentação em `sfdnsres.c` e `bsd.c` para classificar e contar datagramas UDP enviados/recebidos para `nncs1-*` e `nncs2-*` (tanto via `GetAddrInfo` quanto via `GetHostByName`), auxiliando no diagnóstico de falhas de NAT probe.

---

## 7. BCAT Downloader

- **Implementação:** `runtime/services/nextendo_bcat.{c,h}` (PR #104, endurecida no Windows pela PR #147).
- **Características técnicas:**
  - Download HTTPS de `https://nextendo.network/api/bcat/<title_id>` (Violet `01008f6008c5e000` / Scarlet `0100a3d008c5c000`) com TLS ≥ 1.2, `SSL_VERIFY_PEER`, verificação estrita de hostname/IP, parser HTTP/1.1 estrito (incl. `chunked`) e `poll()` não-bloqueante em slices ≤ 100 ms.
  - Descompressor RFC 1951 DEFLATE próprio + CRC-32 + validação LFH/CD contra ZIP Slip, symlinks, nomes inválidos, caminhos UNC/device e ZIP bombs (`4 MB` ZIP / `32 MB` descomprimido).
  - Geração de `bcat_manifest.txt` com tamanhos reais e MD5 (RFC 1321) em staging irmão, swap atômico via `rename()` e recuperação de `.bak.*` após crash.
  - Auto-cura acionada por `bcat.c` quando o cache local não existia ou falhava na validação de conteúdo (preservando cache anterior em caso de falha de rede e sem sobrescrever erros de permissão/symlink).
  - **PR #147:** alinhou `nb_load_windows_root_store()` ao padrão `CurrentUser` + `LocalMachine` `ROOT`, exclusão por `Disallowed`, validação EKU e contagem única via `X509_STORE_get1_all_certs()`, com testes determinísticos `CERT_STORE_PROV_MEMORY`.
- **Limitação e status de validação:** política *seed-only* (sem versionamento/ETag no servidor). **Validado apenas em testes automatizados loopback (incluindo ASan+UBSan+TSan); nunca validado ao vivo no jogo** contra Poké Portal News real.

---

## 8. NgWord2 e GZIP

- **Problema resolvido:** ao entrar em fluxos online com texto/nicknames (como Tera Raids), `nn::ngc::ProfanityFilter` abria o System Data Archive `0100000000000823` (`NgWord2`) via `fsp-srv cmd 202` (`BuiltInSystem = 3`). Sem esse arquivo, o jogo abortava.
- **Solução implementada (`runtime/services/fs.c`, PR #106, corrigida para UBSan na PR #146):**
  - Se o usuário fornecer `systemdata/0100000000000823.bin` real, ele tem precedência automática.
  - Caso contrário, `ngword2_romfs_get()` gera em memória (singleton protegido por `g_ngword2_lock`) uma imagem RomFS válida de **3164 bytes** contendo `version.dat` (`0x00000001`) e os 51 arquivos `ac_*_nx` compartilhando um bloco GZIP RFC 1952 de 24 bytes que descomprime para 195 bytes zero (autômato Aho-Corasick vazio), com `cache_size = 2616 bytes` (abaixo do limite `0x2000` de `ContentsReader::MountContents`).
- **Status:** infraestrutura genérica do Horizon OS — **preservada** no PokeV-Recomp junto com `tools/test_ngword2_romfs.{c,py}` sob ASan+UBSan+TSan no CI.

---

## 9. Union Circle

- **Status:** **VALIDADO em execução real** (`v0.12.0`, 2026-12-05/06).
- **Escopo validado:** 2 instâncias locais independentes (HOST + CLIENT, `LARECOMP_DATA_ROOT` isolados, duas contas Nextendo distintas) em **Pokémon Violet 4.0.0** na mesma LAN.
- **Evidências observadas:**
  - Login OAuth2, `Auth/IssueToken` gRPC, `Gamesync`, probes NAT UDP NNCS, recepção de configuração ICE/TURN (`AllocateIceServerSet`) e estabelecimento de transporte P2P UDP PIA direto na LAN.
  - Criação de Union Circle pelo HOST, ingresso pelo CLIENT, visibilidade mútua simultânea e movimentação sincronizada por ~6,5 minutos, encerrando com `exit code 0` em ambos os processos.
- **Referência histórica preservada:** [`docs/NEXTENDO_ONLINE_MULTIPLAYER_MILESTONE.md`](../NEXTENDO_ONLINE_MULTIPLAYER_MILESTONE.md).

---

## 10. Tera Raid Multiplayer

- **Status:** **VALIDADO em execução real** (`v0.13.0`, PR #106, 2026-12-07).
- **Escopo validado:** Tera Raid **privada via Link Code** entre 2 instâncias locais independentes (HOST + CLIENT) em **Pokémon Violet 4.0.0**, sem alterar `GAMELIB_ID`.
- **Fluxo completo confirmado:** criação da sala privada pelo HOST → ingresso do CLIENT por Link Code → início da batalha → batalha sincronizada até derrotar o chefe da raid → conclusão da raid e captura do Pokémon, com **0 ocorrências** de `2002-1001`, `svcBreak`, `FATAL` ou `[crash]`.
- **Referência histórica preservada:** [`docs/investigations/NEXTENDO-MULTIPLAYER.md`](NEXTENDO-MULTIPLAYER.md).

---

## 11. Investigação de Link Battle (Incompleta)

- **Artefatos históricos preservados:**
  - [`docs/investigations/LINK_BATTLE_CAPTURE.md`](LINK_BATTLE_CAPTURE.md)
  - [`tools/za/link_battle_exp.py`](../../tools/za/link_battle_exp.py) e [`tools/za/link_battle_exp.sh`](../../tools/za/link_battle_exp.sh)
  - [`tools/test_link_battle_exp.py`](../../tools/test_link_battle_exp.py) (mantido no CI)
- **Sintoma histórico observado:**
  - Em testes anteriores de **Link Battle** (`NbrSingle` / `NbrDouble` / `NbrMulti`), duas instâncias completavam o pareamento via Nextendo Gamesync (`51.178.29.194:8463`), selecionavam regras e times, mas **travavam após a confirmação dos times**, enviando apenas um datagrama PIA UDP (`252 B` / `284 B`) com `0 B` recebidos.
- **Instrumentação desenvolvida (PR #96):**
  - 1 breakpoint passivo no host (`bsd_handler`: `bind` + `sendto`) e 11 breakpoints passivos de guest em Pokémon Violet 4.0.0 (`AllocateIceServerSet`, `IceServerConfigGetter`, `TurnJob::StepResolveServerAddress`, `pia.wan_wait_nat`, `pia.wan_wait_relay`, `pia.nat_start`, `AttachMeshJob::CreateMesh`, `AttachMeshJob::JoinMesh`, `pia.proto_0x7c_send`), omitindo polling de alta frequência (`nxe_rx` e `pia.result_err`) para não degradar o tempo real.
- **Limitações e pontos em aberto registrados:**
  - Na tentativa de captura de `2026-12-05`, o endpoint `nncs1` estava fora do ar (`ErrorCode 2318-0201`).
  - `ssl IConnection cmd 17` (`SetSessionCacheMode`) permaneceu `unhandled` no runtime.
  - Em `bsd.c`, `setsockopt` ignorava opções IP-level não mapeadas retornando `0`, enquanto `getsockopt` retornava `BSD_ENOPROTOOPT` para opções não listadas.
- **Conclusão factual:** **não foi possível concluir a nova captura ao vivo nem validar Link Battle após as correções de NNCS (#103), SSL/DNS/NgWord2 (#106)** antes do encerramento definitivo do Nextendo. Esta investigação **não** representa uma correção concluída.

---

## 12. Link Trade e Surprise Trade

- **Arquitetura:** o runtime HLE não continha lógica específica de jogo para trocas; todo o protocolo (inicialização, pareamento, troca de ofertas, confirmação, serialização PK9 e tratamento de erros) executava no binário recompilado do jogo sobre `NPLN gRPC` + `PIA UDP` + commits atômicos de save em `fsp-srv` (`runtime/services/fs.c`).
- **Status:** **NÃO VALIDADO.** Nenhuma sessão dual-client de Link Trade ou Surprise Trade foi executada ou validada em PokeV-Recomp (integridade PK9, sincronização, persistência pós-troca e desconexão mid-trade permaneceram sem evidência ao vivo).

---

## 13. Tabela Consolidada de Estado Funcional Real

| Funcionalidade / Cenário | Status real | Evidência / Observação |
|---|---|---|
| **OAuth2 PKCE (Linux, Windows 10, Windows 11)** | **Validado em execução real** | Confirmado em Linux, Win 11 e Win 10 (Issue #105 / PR #107 / `v0.13.1`). |
| **Union Circle (2 instâncias locais, Violet 4.0.0)** | **Validado em execução real** | Sessão de ~6,5 min com visibilidade e movimentação mútuas (`v0.12.0`). |
| **Tera Raid privada via Link Code (2 instâncias locais, Violet 4.0.0)** | **Validado em execução real** | Criação de sala, ingresso, batalha sincronizada e captura (`v0.13.0`, PR #106). |
| **BCAT local offline (manifest + MD5)** | **Validado em runtime + CI** | `Done (0x0)` em runtime + `tools/test_bcat.py`. Preservado. |
| **NgWord2 sintético + GZIP RFC 1952** | **Validado em runtime + CI** | Validado em Tera Raid + `tools/test_ngword2_romfs.py` (ASan/UBSan/TSan). Preservado. |
| **Link Battle (Single / Double / Multi)** | **Não validado** | Travamento histórico pós-confirmação de time; captura pós-#106/#103 não concluída antes do encerramento do servidor. |
| **Link Trade** | **Não validado** | 0 execuções dual-client concluídas. |
| **Surprise Trade** | **Não validado** | 0 execuções concluídas. |
| **BCAT Downloader ao vivo (Poké Portal News)** | **Não validado ao vivo** | Validado apenas em testes loopback HTTPS (`test_nextendo_bcat.py`). |
| **WAN / NAT restritivo / TURN relay** | **Não validado** | Configuração TURN recebida em LAN, mas tráfego `Allocate`/`ChannelBind` não exercitado. |
| **Matchmaking público (Tera Raid aleatória)** | **Não validado** | Apenas Link Code privado testado. |
| **Sessões com 3 ou 4 jogadores** | **Não validado** | Apenas 2 instâncias simultâneas testadas. |
| **Pokémon Scarlet online** | **Não validado** | Toda validação ao vivo foi exclusiva de Pokémon Violet 4.0.0. |

---

## 14. Problemas Encontrados e Soluções

1. **Bloqueio de `id_token` / BAAS (`acc:u0`):** o jogo abortava antes de abrir sockets sem credencial e licença de rede; resolvido com handoff em memória + JWT RS256 efêmero (`npln-reference`) e resposta local em `cmd 170`/`100`.
2. **Fiber abort após tentativas NPLN (`runtime/hle/fiber.c`):** investigado e coberto por `tools/test_fiber.c`.
3. **Crash `SIGSEGV` offline no Union Circle (`nn::ldn::Initialize`):** resolvido com implementação fail-clean de `ldn:u` (`runtime/services/ldn.c`).
4. **`sfdnsres cmd 10` ausente:** impedia resolução de `nex.nextendo.network` em Tera Raids (`ApplicationErrorCode 7`); resolvido implementando `GetHostByName` (`cmd 2`/`10`) em `sfdnsres.c`.
5. **Mapeamento incorreto na ABI `ssl IConnection`:** `cmd 22/23` estavam mapeados como ALPN em vez de `SetOption`/`GetOption`, derrubando conexões TCP com `tx=0 rx=0`; corrigido em `ssl.c` (`cmd 22/23` Option, `cmd 26/27` ALPN).
6. **`TLS hostname mismatch` (`2123-0207`):** `nsd.c` não expandia `%` → `lp1` e reescrevia o hostname antes do TLS; corrigido preservando o SNI Nintendo e delegando redirecionamento de IP ao `sfdnsres`.
7. **Ausência do System Data Archive `NgWord2` (`0100000000000823`):** causava falha ao entrar em Tera Raids; resolvido com RomFS sintético em memória + GZIP RFC 1952 em `fs.c`.
8. **Falha de TLS OAuth no Windows 10/11 (Issue #105):** OpenSSL empacotado sem CA store; resolvido carregando `CurrentUser` + `LocalMachine` `ROOT`/`Disallowed` + EKU via `crypt32` (PR #107).
9. **Stores/loads `uint64_t` desalinhados em `IpcResp.data` (UBSan):** detectados e corrigidos em `bcat.c` (`51be4413`) e `fs.c` (PR #146).

---

## 15. Testes Automatizados

- **Criados durante a frente Nextendo:**
  - `tools/test_net_services.{c,py}`: cobertura dos serviços Horizon (`bsd`, `sfdnsres`, `ssl`, `nsd`, `ntc`, `acc`, `nifm`, `ldn`, `am`) + testes específicos Nextendo (estes últimos removidos na descontinuação, mantendo os testes HLE genéricos).
  - `tools/test_bcat.{c,py}`: cobertura do serviço BCAT local offline (preservado).
  - `tools/test_nextendo_bcat.{c,py}`: ~20 cenários loopback HTTPS, HTTP/1.1 framing, 18 casos ZIP/DEFLATE, fault injection, `CERT_STORE_PROV_MEMORY` Windows, ASan+UBSan+TSan (removido junto com `nextendo_bcat.{c,h}`).
  - `tools/test_ngword2_romfs.{c,py}`: estrutura RomFS, descompressão `zlib`, `fsp-srv cmd 202`, 16 threads concorrentes, ASan+UBSan+TSan (preservado no CI pela PR #146).
  - `tools/test_link_battle_exp.py`: testes offline da instrumentação passiva de Link Battle (preservado no CI pela PR #146).

---

## 16. Limitações Técnicas

- **Dependência de infraestrutura externa:** toda a funcionalidade online dependia de um servidor comunitário terceiro (`nextendo.network`), sem controle sobre uptime ou continuidade.
- **Sem validação cross-network (WAN/TURN):** apenas LAN com 2 instâncias foi exercitada em execução real.
- **`ssl IConnection cmd 17` (`SetSessionCacheMode`):** permaneceu como stub `unhandled`.
- **`NgWord2` sintético:** não inclui lista proprietária de palavras (mantém apenas checagem de `@` nativa do jogo); arquivos reais em `systemdata/0100000000000823.bin` continuam tendo precedência.
- **BCAT seed-only:** sem mecanismo de atualização incremental quando um cache local válido já existia.

---

## 17. Lições Aprendidas

1. **Separar HLE genérico do Horizon OS do backend específico:** manter `bsd`, `ssl`, `sfdnsres`, `nsd`, `nifm`, `ntc`, `bcat`, `ldn` e `NgWord2` desacoplados permite remover um backend descontinuado sem descartar meses de engenharia do sistema operacional do Switch.
2. **Não acoplar pipelines de release a servidores externos vivos:** o smoke test em `.github/workflows/build-all.yml` fazia handshake TLS ao vivo em `nextendo.network:443`; testes de CI/release devem depender apenas de loopback determinístico.
3. **Preservar `GAMELIB_ID` e manter opt-in fail-closed:** permitiu iterar rapidamente no runtime sem impor recompilações de 20 minutos aos usuários nem degradar o modo offline.
4. **Rodar ASan, UBSan e TSan no CI cedo:** os sanitizers capturaram bugs reais de alinhamento (`bcat.c`, `fs.c`) e concorrência que compiladores padrão deixavam passar.
5. **Documentar rigorosamente o que foi e o que não foi validado:** evitar declarar features prontas por mera compilação ou sucesso de um modo distinto (ex.: Union Circle/Tera Raid não provam Link Battle ou Link Trade).

---

## 18. Componentes Removidos vs. Melhorias Preservadas

### Removidos na descontinuação
- `runtime/services/nextendo_auth.{c,h}` (OAuth2 PKCE, loopback HTTP, Play Gate)
- `runtime/services/nextendo_id_token.{c,h}` (token store em memória)
- `runtime/services/nextendo_experiment.{c,h}` (perfis `npln-reference`, RSA-2048 efêmero, tracking NNCS)
- `runtime/services/nextendo_grpc_roots.{c,h}` (layer RomFS virtual `data:/pokev_nextendo/grpc_roots.pem`)
- `runtime/services/nextendo_bcat.{c,h}` (downloader HTTPS Nextendo BCAT, incluindo código da PR #147)
- `runtime/services/tls_peek.{c,h}` (tracer TLS exclusivo de sockets Nextendo/NPLN)
- `tools/test_nextendo_bcat.{c,py}` e entradas correspondentes em `.github/workflows/ci.yml`
- Aba `TAB_ONLINE` e Play Gate em `runtime/ui/launcher.mm`; handoff Nextendo em `runtime/main.c`
- Acoplamentos `nextendo_*` / `nxe_*` / `nncs` em `acc.c`, `bsd.c`, `fs.c`, `nsd.c`, `ntc.c`, `sfdnsres.c`, `ssl.c`, `nifm.c`, `bcat.c`
- Smoke test Nextendo ao vivo em `.github/workflows/build-all.yml` e subtestes exclusivamente Nextendo em `tools/test_net_services.{c,py}`
- Referências operacionais ao Nextendo em `README.pt-BR.md`

### Preservados no PokeV-Recomp
- **Serviços Horizon OS genéricos:** `bsd.c`, `ssl.c` (com ABI `cmd 22/23/26/27` corrigida), `sfdnsres.c` (`cmd 2/6/10/12`), `nsd.c` (expansão `%` → `lp1`), `nifm.c`, `ntc.c`, `net_common.{c,h}`, `acc.c`, `am.c`, `ldn.c`, `bcat.{c,h}` (cache local offline + MD5/manifest).
- **NgWord2 sintético + GZIP RFC 1952 + Fix UBSan (PR #146):** `runtime/services/fs.c`, `tools/test_ngword2_romfs.{c,py}` (com ASan+UBSan+TSan no CI).
- **Melhorias genéricas de Windows e build (PR #148):** APIs Unicode `W` em `runtime/paths.c`, Zig cache Unicode e log de `TEMP`/`TMP` em `runtime/gamebuild.c`, `FAIL_BUILD` sanitizado em `runtime/ui/launcher.mm`, testes em `test_data_move` e `test_gamebuild_resume`.
- **Compatibilidade de `larecomp.ini` e cheats:** campos genéricos `net_enabled` (default `false`), `net_redirect_host` e `net_ca_file` em `runtime/settings.{h,c}` (preservando `sv_tera_raid_shiny.c` e saves/configurações existentes).
- **Investigação histórica de Link Battle:** `docs/investigations/LINK_BATTLE_CAPTURE.md`, `tools/za/link_battle_exp.{py,sh}`, `tools/test_link_battle_exp.py` (no CI).
- **Documentação histórica:** `docs/NEXTENDO_ONLINE_MULTIPLAYER_MILESTONE.md`, `docs/BCAT_LOCAL_CACHE.md`, `docs/investigations/NEXTENDO*.md`, `docs/releases/v0.10.0..v0.14.0.md` e este postmortem.
