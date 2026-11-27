"""CardioLink - medição dos tempos de resposta (item 7 da entrega final).

Faz 4 medições para cada atuador e para o sensor, pelo broker MQTT, e gera:
  resultados.csv      todas as medições (com os tempos brutos)
  tabela.md           a tabela "Núm. medida | Sensor/atuador | Tempo de resposta" com as médias
  grafico_tempos.png  gráfico de barras com as 4 medições e a média de cada item

Como os relógios do computador e do ESP32 não são exatamente iguais, os tempos de ida
são estimados pelo tempo de ida e volta (RTT) dividido por 2, que não depende dos relógios:
  - Atuador (comando -> ação): o computador publica o comando e espera a confirmação
    (tópico ack), que o ESP32 publica logo depois de acionar o atuador.
    tempo = (RTT - exec_ms) / 2 + exec_ms
    exec_ms = tempo entre o comando chegar ao ESP32 e o atuador ser acionado.
  - Sensor (detecção -> MQTT): o ESP32 publica um evento quando detecta o dedo, informando
    o atraso interno (atraso_ms, da detecção até a publicação).
    tempo = atraso_ms + (RTT do ping / 2)

Uso:  python medir_tempos.py            (precisa de: pip install paho-mqtt matplotlib)
"""
import csv
import json
import os
import statistics
import sys
import threading
import time
import uuid
from pathlib import Path

import paho.mqtt.client as mqtt

BROKER, PORTA = "broker.hivemq.com", 1883
BASE = os.environ.get("CARDIOLINK_BASE", "cardiolink/paciente1")   # o mesmo TOPICO_BASE do config.h
N = 4                                  # medições por item
AQUI = Path(os.environ.get("CARDIOLINK_SAIDA", Path(__file__).resolve().parent))

acks, eventos = {}, []
chegou = threading.Condition()


def ao_receber(_c, _u, m):
    agora = time.perf_counter()
    try:
        d = json.loads(m.payload.decode())
    except ValueError:
        return
    with chegou:
        if m.topic.endswith("/ack"):
            acks[d.get("id", "")] = (agora, d)
        elif m.topic.endswith("/evento"):
            eventos.append((agora, time.time(), d))
        chegou.notify_all()


def esperar(cond, segundos):
    fim = time.time() + segundos
    with chegou:
        while not cond():
            falta = fim - time.time()
            if falta <= 0:
                return False
            chegou.wait(falta)
    return True


def comando(cli, topico, carga_por_id):
    """Publica um comando e devolve (rtt_ms, exec_ms) quando a confirmação chega."""
    i = uuid.uuid4().hex[:6]
    t0 = time.perf_counter()
    cli.publish(f"{BASE}/{topico}", carga_por_id(i), qos=1)
    if not esperar(lambda: i in acks, 10):
        return None
    t1, d = acks[i]
    return (t1 - t0) * 1000, float(d.get("exec_ms", 0))


def main():
    cli = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="cardiolink-medicao-" + uuid.uuid4().hex[:4])
    cli.on_message = ao_receber
    print(f"Conectando em {BROKER}:{PORTA} ...")
    cli.connect(BROKER, PORTA, keepalive=30)
    cli.subscribe([(f"{BASE}/ack", 1), (f"{BASE}/evento", 1)])
    cli.loop_start()
    time.sleep(1.5)

    linhas = []
    # 1) rede: ping (usado para estimar a ida da mensagem do sensor)
    print("\n[1/4] Medindo a rede (ping pelo broker)...")
    rtts = []
    for k in range(6):
        r = comando(cli, "ping", lambda i: i)
        if r is None:
            sys.exit("O ESP32 não respondeu ao ping. Ele está ligado e com 'MQTT:OK' no display?")
        rtts.append(r[0])
        time.sleep(0.5)
    ida = statistics.median(rtts) / 2
    print(f"      RTT mediano: {statistics.median(rtts):.0f} ms  ->  ida estimada: {ida:.0f} ms")

    # 2) atuador buzzer
    print("\n[2/4] Atuador 1: buzzer (comando 'testar')")
    for k in range(1, N + 1):
        r = comando(cli, "buzzer", lambda i: f"testar:{i}")
        if r is None:
            sys.exit("Sem confirmação do buzzer.")
        t = (r[0] - r[1]) / 2 + r[1]
        linhas.append(dict(item="Buzzer (atuador)", medida=k, tempo_ms=round(t, 1), rtt_ms=round(r[0], 1), interno_ms=r[1]))
        print(f"      medida {k}: {t:.0f} ms")
        time.sleep(2.5)

    # 3) atuador OLED
    print("\n[3/4] Atuador 2: display OLED (mensagem remota)")
    for k in range(1, N + 1):
        r = comando(cli, "display", lambda i, k=k: f"{i}|Teste MQTT {k}")
        if r is None:
            sys.exit("Sem confirmação do display.")
        t = (r[0] - r[1]) / 2 + r[1]
        linhas.append(dict(item="Display OLED (atuador)", medida=k, tempo_ms=round(t, 1), rtt_ms=round(r[0], 1), interno_ms=r[1]))
        print(f"      medida {k}: {t:.0f} ms")
        time.sleep(1.5)

    # 4) sensor
    print("\n[4/4] Sensor MAX30102 (detecção do dedo -> mensagem no broker)")
    for k in range(1, N + 1):
        input(f"      Medida {k}: TIRE o dedo do sensor, depois aperte Enter e COLOQUE o dedo...")
        antes = len(eventos)
        if not esperar(lambda: len(eventos) > antes, 30):
            sys.exit("Nenhum evento do sensor chegou em 30 s.")
        _t, _epoch, d = eventos[-1]
        t = float(d.get("atraso_ms", 0)) + ida
        linhas.append(dict(item="Sensor MAX30102", medida=k, tempo_ms=round(t, 1), rtt_ms=round(ida * 2, 1), interno_ms=float(d.get("atraso_ms", 0))))
        print(f"      medida {k}: {t:.0f} ms")

    cli.loop_stop()
    cli.disconnect()
    salvar(linhas)


def salvar(linhas):
    with open(AQUI / "resultados.csv", "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=["item", "medida", "tempo_ms", "rtt_ms", "interno_ms"])
        w.writeheader(); w.writerows(linhas)

    itens = list(dict.fromkeys(l["item"] for l in linhas))
    md = ["| Núm. medida | Sensor/atuador | Tempo de resposta |", "|---|---|---|"]
    for it in itens:
        for l in (x for x in linhas if x["item"] == it):
            md.append(f"| {l['medida']} | {it} | {l['tempo_ms']:.0f} ms |")
        md.append(f"| **Média** | **{it}** | **{statistics.mean(x['tempo_ms'] for x in linhas if x['item'] == it):.0f} ms** |")
    (AQUI / "tabela.md").write_text("\n".join(md) + "\n", encoding="utf-8")
    print("\n" + "\n".join(md))

    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(figsize=(8, 4.2), dpi=150)
    cores = ["#c1121f", "#2a9d8f", "#3a86ff"]
    x0 = 0
    for c, it in zip(cores, itens):
        v = [x["tempo_ms"] for x in linhas if x["item"] == it]
        xs = [x0 + i for i in range(len(v))]
        ax.bar(xs, v, color=c, width=0.8, label=it)
        m = statistics.mean(v)
        ax.hlines(m, xs[0] - 0.4, xs[-1] + 0.4, colors="#222", linestyles="--", linewidth=1)
        ax.text(xs[-1] + 0.45, m, f"média {m:.0f} ms", va="center", fontsize=8)
        x0 += len(v) + 1.5
    ax.set_xticks([])
    ax.set_xlim(-0.8, x0 + 0.6)
    ax.set_ylim(0, max(l["tempo_ms"] for l in linhas) * 1.35)
    ax.set_ylabel("Tempo de resposta (ms)")
    ax.set_title("CardioLink - tempos de resposta via MQTT (4 medições por item)")
    ax.legend(fontsize=8, loc="upper center", ncol=3, frameon=False)
    ax.spines[["top", "right"]].set_visible(False)
    fig.tight_layout()
    fig.savefig(AQUI / "grafico_tempos.png")
    print(f"\nArquivos salvos em {AQUI}: resultados.csv, tabela.md, grafico_tempos.png")


if __name__ == "__main__":
    main()
