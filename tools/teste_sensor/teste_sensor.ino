/*
 * ======================================================================================
 * TESTE DE BANCADA: SENSOR ULTRASSÔNICO (ISOLADO)
 * ======================================================================================
 * OBJETIVO: Verificar integridade física do sensor e conexões.
 * HARDWARE: 
 * - TRIG: GPIO 33
 * - ECHO: GPIO 32
 * - VCC:  5V (Direto)
 * - GND:  GND (Direto)
 * ======================================================================================
 */

#define PIN_TRIG 33
#define PIN_ECHO 32
#define PIN_LED  2

void setup() {
  // Inicializa Serial com velocidade alta para debug preciso
  Serial.begin(115200);
  while(!Serial); // Aguarda a serial abrir

  Serial.println("\n\n=== INICIANDO TESTE ISOLADO DO SENSOR ===");
  
  // Configuração dos Pinos
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT); // ECHO é entrada!
  pinMode(PIN_LED, OUTPUT);
  
  // Garante que o Trigger inicie baixo
  digitalWrite(PIN_TRIG, LOW);
  delay(500);
}

void loop() {
  Serial.println("------------------------------------------------");
  
  // 1. Sinalização Visual (LED ON)
  digitalWrite(PIN_LED, HIGH);
  
  // 2. Processo de Disparo (Trigger)
  // O sensor precisa de um pulso HIGH de pelo menos 10us
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(5);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  
  // 3. Leitura do Retorno (Echo)
  // pulseIn espera o pino ir para HIGH e conta quanto tempo fica lá.
  // Timeout de 30.000us (30ms) equivale a aprox. 5 metros.
  // Se não voltar nada em 30ms, retorna 0.
  unsigned long duration = pulseIn(PIN_ECHO, HIGH, 30000);
  
  // 4. Cálculo
  float distanceCm = 0;
  
  if (duration == 0) {
    Serial.println("[ERRO] Sem retorno do sensor (Timeout ou Desconectado).");
    Serial.println("       Verifique: VCC (5V?), GND, Fio ECHO solto?");
  } else {
    // Velocidade do som: 343m/s => 0.0343 cm/us
    // Dividido por 2 (ida e volta)
    distanceCm = (duration * 0.0343) / 2;
    
    Serial.print("Tempo de Voo (Raw): ");
    Serial.print(duration);
    Serial.println(" us");
    
    Serial.print("Distancia Calculada: ");
    Serial.print(distanceCm);
    Serial.println(" cm");
  }
  
  // 5. Finalização
  digitalWrite(PIN_LED, LOW);
  
  // Aguarda 2 segundos (reduzi para ser mais dinâmico que 5s)
  delay(2000); 
}