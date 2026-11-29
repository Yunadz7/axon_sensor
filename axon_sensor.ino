
import serial
import time
import json
import mysql.connector

PORTA = "COM3"
BAUDRATE = 115200
INTERVALO_BANCO = 1

arduino = None
cursor = None
conexao = None

try:
    # ======================================
    # MYSQL
    # ======================================

    conexao = mysql.connector.connect(
        host="localhost",
        user="root",
        password="",
        database="axon",
        autocommit=True
    )

    cursor = conexao.cursor()

    cursor.execute("""
        SELECT usuario_id
        FROM dispositivo_ativo
        WHERE id = 1
        LIMIT 1
    """)

    resultado = cursor.fetchone()
    usuario_id = resultado[0] if resultado else 1

    print("Banco conectado!")
    print("Usuário:", usuario_id)

    # ======================================
    # ESP32
    # ======================================

    arduino = serial.Serial(
        PORTA,
        BAUDRATE,
        timeout=1
    )

    time.sleep(2)

    # Limpa mensagens antigas do buffer serial
    arduino.reset_input_buffer()

    print("ESP32 conectado!")
    print("Monitoramento iniciado.\n")

    ultima_gravacao = 0
    ultimo_estado_alerta = False

    # ======================================
    # LEITURA
    # ======================================

    while True:

        linha = arduino.readline().decode(
            "utf-8",
            errors="ignore"
        ).strip()

        if not linha:
            continue

        try:
            dados = json.loads(linha)
        except (json.JSONDecodeError, TypeError):
            continue

        if not isinstance(dados, dict) or "bpm" not in dados:
            continue

        bpm = int(dados.get("bpm") or 0)
        spo2 = int(dados.get("spo2") or 0)

        alerta = bool(dados.get("alerta", bpm > 100))

        # ==================================
        # EXIBIÇÃO LIMPA
        # ==================================

        print(
            f"BPM: {bpm} | "
            f"SpO2: {spo2} | "
            f"Alerta: {alerta}"
        )

        if alerta and not ultimo_estado_alerta:
            print("AVISO: Frequência cardíaca elevada!")

        ultimo_estado_alerta = alerta

        # ==================================
        # MYSQL
        # ==================================

        agora = time.time()

        if agora - ultima_gravacao >= INTERVALO_BANCO:

            cursor.execute("""
                INSERT INTO leituras_sensor
                (usuario_id, bpm, spo2)
                VALUES (%s, %s, %s)
            """, (
                usuario_id,
                bpm if bpm > 0 else None,
                spo2 if spo2 > 0 else None
            ))

            ultima_gravacao = agora

except KeyboardInterrupt:
    print("\nMonitoramento encerrado.")

except (serial.SerialException, mysql.connector.Error) as erro:
    print("Erro:", erro)

finally:

    if arduino is not None and arduino.is_open:
        arduino.close()

    if cursor is not None:
        cursor.close()

    if conexao is not None and conexao.is_connected():
        conexao.close()

    print("Conexões encerradas.")
