#include <EEPROM.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>
#include <SoftwareSerial.h>
#include <DFRobotDFPlayerMini.h>

// Configurações das 2 Matrizes 8x32 (4 + 4 = 8 módulos)
#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 8
#define CLK_PIN 3   // D3
#define DATA_PIN 5  // D5 (DIN)
#define CS_PIN 4    // D4

MD_Parola P = MD_Parola(HARDWARE_TYPE, DATA_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);

// Configurações do DFPlayer Mini (TX no D10, RX no D11)
SoftwareSerial mySoftwareSerial(10, 11);
DFRobotDFPlayerMini myDFPlayer;

// Memória (Recorde)
int enderecoRecorde = 0;
unsigned int recordeAtual = 0;

// Pinos de entrada
const int btnStart = 2;        // Pino D2 (Botão Start)
const int sensorCesta = 6;     // Pino D6 (OUT do Sensor Infravermelho)
const int btnResetRecorde = 8; // Pino D8 ("Botão fantasma" para resetar EEPROM com GND)
const int pinoVolume = A1;     // Pino A1 (Potenciômetro 10K de volume)

// Estados do jogo e Áudio
bool jogoIniciado = false;
unsigned int pontosAtuais = 0;
bool bolaPassando = false;
int musicaFundoAtual = 5;
int volumeAtual = -1;
unsigned long ultimaLeituraVolume = 0;

// Variáveis do Cronômetro (Timer)
const int tempoTotalJogo = 45; // Duração da partida em segundos
int tempoRestante = 0;
unsigned long ultimoSegundo = 0;

// Variáveis para alternar a Tela de Espera
unsigned long ultimaTrocaEspera = 0;
bool mostrandoRotulosEspera = true;

// Buffers de texto para as duas telas
char textoRelogio[10];
char textoPontos[10];
char textoRecorde[10];

void setup() {
  Serial.begin(9600);
  mySoftwareSerial.begin(9600);

  randomSeed(analogRead(A0)); // Garante sorteio diferente a cada partida

  pinMode(btnStart, INPUT_PULLUP);
  pinMode(sensorCesta, INPUT);
  pinMode(btnResetRecorde, INPUT_PULLUP); // Mantém D8 em HIGH enquanto desconectado

  // Inicializa a biblioteca com 2 ZONAS independentes
  P.begin(2);
  P.displayClear();

  // Configura Zona 0 (Matriz 1: módulos 0 a 3 -> Timer / Max PT)
  P.setZone(0, 0, 3);
  P.setTextAlignment(0, PA_CENTER);
  P.setIntensity(0, 0); // Brilho mínimo na Zona 0

  // Configura Zona 1 (Matriz 2: módulos 4 a 7 -> Pontuação / Last PT)
  P.setZone(1, 4, 7);
  P.setTextAlignment(1, PA_CENTER);
  P.setIntensity(1, 0); // Brilho mínimo na Zona 1

  // Inicializa o módulo de áudio (com ajuste para chips paralelos)
  if (!myDFPlayer.begin(mySoftwareSerial, true, false)) {
    Serial.println("Erro no DFPlayer! Verifique fios e cartao SD.");
  } else {
    Serial.println("DFPlayer pronto!");
    atualizarVolume(true);
  }

  // Lê o recorde salvo na EEPROM
  EEPROM.get(enderecoRecorde, recordeAtual);
  if (recordeAtual == 65535) {
    recordeAtual = 0;
    EEPROM.put(enderecoRecorde, recordeAtual);
  }

  iniciarTelaEspera();
}

void loop() {
  P.displayAnimate();
  atualizarVolume(false);

  // Se o jogo NÃO está rodando, atualiza tela de espera e verifica reset da EEPROM
  if (!jogoIniciado) {
    atualizarTelaEspera();

    // Verifica se o pino D8 foi encostado no GND para zerar o recorde
    if (digitalRead(btnResetRecorde) == LOW) {
      delay(50); // Debounce
      recordeAtual = 0;
      EEPROM.put(enderecoRecorde, recordeAtual);
      Serial.println("Recorde zerado na EEPROM!");

      exibirTextoZona(0, "RESET");
      exibirTextoZona(1, "0");
      delay(1500);
      iniciarTelaEspera();
    }
  }

  // Botão Start pressionado
  if (!jogoIniciado && digitalRead(btnStart) == LOW) {
    delay(50);

    // Limpa a Matriz 2 e exibe "Play!" na Matriz 1
    P.displayClear(1);
    P.setTextAlignment(0, PA_CENTER);
    exibirTextoZona(0, "Play!");

    // Dispara áudio de início (0011 ou 0012) logo após "Play!"
    int audioInicio = random(11, 13); // Sorteia 11 ou 12
    myDFPlayer.playMp3Folder(audioInicio);
    delay(800);

    for (int cont = 3; cont > 0; cont--) {
      char num[4];
      sprintf(num, "%d", cont);
      exibirTextoZona(0, num);
      delay(700);
    }

    exibirTextoZona(0, "Go!!!");

    // 1. Zera placar, inicia o timer e atualiza as 2 matrizes
    pontosAtuais = 0;
    bolaPassando = false;
    tempoRestante = tempoTotalJogo;
    ultimoSegundo = millis();
    jogoIniciado = true;

    mostrarRelogio(tempoRestante);
    mostrarPontos(pontosAtuais);

    // 2. Manda tocar a música de fundo (com reforço para garantir que o chip aceite)
    delay(250);
    musicaFundoAtual = random(7, 11);
    delay(250);
    myDFPlayer.playMp3Folder(musicaFundoAtual);
    Serial.println(musicaFundoAtual);
    delay(700);
  }

  // Executa a lógica do jogo enquanto estiver ativo
  if (jogoIniciado) {
    gameRunning();
  }
}

void atualizarVolume(bool forcar) {
  unsigned long agora = millis();
  if (!forcar && (agora - ultimaLeituraVolume < 150)) {
    return;
  }
  ultimaLeituraVolume = agora;

  int leituraPot = analogRead(pinoVolume);
  int novoVolume = map(leituraPot, 0, 1023, 0, 30);

  if (forcar || novoVolume != volumeAtual) {
    volumeAtual = novoVolume;
    myDFPlayer.volume(volumeAtual);
  }
}

void gameRunning() {
  atualizarTimer(); // Atualiza Zona 0 (Relógio)
  verificarCesta(); // Atualiza Zona 1 (Pontos)
}

void verificarCesta() {
  int leitura = digitalRead(sensorCesta);

  if (leitura == LOW && !bolaPassando) {
    bolaPassando = true;
    pontosAtuais += 2; // Atualiza os pontos imediatamente na Matriz 2
    mostrarPontos(pontosAtuais);
  }

  if (leitura == HIGH && bolaPassando) {
    bolaPassando = false;
  }
}

void atualizarTimer() {
  unsigned long agora = millis();
  if (agora - ultimoSegundo >= 1000) {
    ultimoSegundo = agora;
    tempoRestante--;

    if (tempoRestante > 0) {
      mostrarRelogio(tempoRestante);
    } else {
      // --- O TEMPO ACABOU! ---
      myDFPlayer.playMp3Folder(1); // Toca 0001.mp3 (alarme fim do tempo)
      exibirTextoZona(0, "FIM!");
      delay(3200); // Aguarda o alarme terminar

      // Dispara áudio final (0013 ou 0014) com reforço
      int audioFinal = random(13, 15); // Sorteia 13 ou 14
      myDFPlayer.playMp3Folder(audioFinal);
      delay(200);
      myDFPlayer.playMp3Folder(audioFinal);
      delay(2500); // Aguarda o áudio final tocar antes de voltar à tela de espera

      // Verifica se bateu o recorde e salva na EEPROM
      if (pontosAtuais > recordeAtual) {
        recordeAtual = pontosAtuais;
        EEPROM.put(enderecoRecorde, recordeAtual);

        exibirTextoZona(0, "REC!");
        exibirTextoZona(1, "NEW!");
        delay(1500);
      }

      jogoIniciado = false;
      iniciarTelaEspera();
    }
  }
}

// --- Funções Auxiliares de Exibição nas Zonas ---
void exibirTextoZona(uint8_t zona, const char* msg) {
  P.displayZoneText(zona, msg, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  P.displayAnimate();
}

void mostrarRelogio(int totalSegundos) {
  int minutos = totalSegundos / 60;
  int segundos = totalSegundos % 60;
  sprintf(textoRelogio, "%02d:%02d", minutos, segundos);
  exibirTextoZona(0, textoRelogio);
}

void mostrarPontos(unsigned int pts) {
  sprintf(textoPontos, "%u", pts);
  exibirTextoZona(1, textoPontos);
}

// Prepara o estado inicial da tela de espera (Rótulos nas duas telas)
void iniciarTelaEspera() {
  mostrandoRotulosEspera = true;
  ultimaTrocaEspera = millis();
  exibirTextoZona(0, "MAX PT");
  exibirTextoZona(1, "LAST");
}

// Alterna entre os rótulos ("MAX PT" / "LAST") e os valores (Recorde / Última pontuação)
void atualizarTelaEspera() {
  unsigned long agora = millis();
  if (agora - ultimaTrocaEspera >= 2000) { // Troca a cada 2 segundos
    ultimaTrocaEspera = agora;
    mostrandoRotulosEspera = !mostrandoRotulosEspera;

    if (mostrandoRotulosEspera) {
      exibirTextoZona(0, "MAX PT");
      exibirTextoZona(1, "LAST");
    } else {
      // Zona 0 mostra o Recorde Máximo
      sprintf(textoRecorde, "%u", recordeAtual);
      P.displayZoneText(0, textoRecorde, PA_RIGHT, 0, 0, PA_PRINT, PA_NO_EFFECT);

      // Zona 1 mostra a pontuação da última partida
      sprintf(textoPontos, "%u", pontosAtuais);
      P.displayZoneText(1, textoPontos, PA_RIGHT, 0, 0, PA_PRINT, PA_NO_EFFECT);

      P.displayAnimate();
    }
  }
}
