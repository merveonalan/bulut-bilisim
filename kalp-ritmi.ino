#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <ESP32Servo.h>

LiquidCrystal_I2C lcd(0x27, 16, 2);

Servo girisServo;
Servo cikisServo;

// --- PİN TANIMLAMALARI ---
const int girisServoPin = 13;
const int cikisServoPin = 14;

// Giriş Sensörü
const int girisTrig = 4;
const int girisEcho = 16;

// Çıkış Sensörü
const int cikisTrig = 17;
const int cikisEcho = 5;

// İçerideki Tek Park Sensörü
const int parkTrig = 18;
const int parkEcho = 25;

// Mesafe Eşiği (cm)
const int esikMesafe = 20;

// Bariyer açık kalma süresi (ms)
const int bariyerBeklemeSuresi = 3000;

void setup() {
  Serial.begin(115200);

  girisServo.attach(girisServoPin);
  cikisServo.attach(cikisServoPin);
  girisServo.write(0);
  cikisServo.write(0);

  pinMode(girisTrig, OUTPUT);
  pinMode(girisEcho, INPUT);
  pinMode(cikisTrig, OUTPUT);
  pinMode(cikisEcho, INPUT);
  pinMode(parkTrig, OUTPUT);
  pinMode(parkEcho, INPUT);

  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("  ESP32 Otopark");
  lcd.setCursor(0, 1);
  lcd.print("  Baslatiliyor..");
  delay(1500);
  lcd.clear();
}

long mesafeOlcu(int trigPin, int echoPin) {
  digitalWrite(trigPin, LOW);
  delayMicroseconds(2);
  digitalWrite(trigPin, HIGH);
  delayMicroseconds(10);
  digitalWrite(trigPin, LOW);
  long duration = pulseIn(echoPin, HIGH, 30000);
  if (duration == 0) return 400;
  return duration * 0.034 / 2;
}

void bariyerAc(Servo &servo, String yon) {
  servo.write(90);
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print(yon + " Bariyeri");
  lcd.setCursor(0, 1);
  lcd.print("Acik...");
  delay(bariyerBeklemeSuresi);
  servo.write(0);
  lcd.clear();
}

void loop() {
  long gMesafe = mesafeOlcu(girisTrig, girisEcho);
  long cMesafe = mesafeOlcu(cikisTrig, cikisEcho);
  long pMesafe = mesafeOlcu(parkTrig, parkEcho);

  bool parkDolu = (pMesafe < esikMesafe && pMesafe > 0);

  Serial.print("Giris: "); Serial.print(gMesafe);
  Serial.print(" cm | Cikis: "); Serial.print(cMesafe);
  Serial.print(" cm | Park: "); Serial.print(pMesafe);
  Serial.println(" cm");

  // Giriş bariyeri — park doluysa açma
  if (gMesafe < esikMesafe && gMesafe > 0) {
    if (!parkDolu) {
      bariyerAc(girisServo, "Giris");
    } else {
      // Park dolu uyarısı göster
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("PARK DOLU!");
      lcd.setCursor(0, 1);
      lcd.print("Giris Kapali");
      delay(2000);
      lcd.clear();
    }
  }

  // Çıkış bariyeri — her zaman açılır
  if (cMesafe < esikMesafe && cMesafe > 0) {
    bariyerAc(cikisServo, "Cikis");
  }

  // Normal LCD ekranı
  lcd.setCursor(0, 0);
  lcd.print("Park:");
  lcd.print(parkDolu ? "DOLU   " : "BOS    ");

  lcd.setCursor(0, 1);
  lcd.print("G:");
  lcd.print(gMesafe);
  lcd.print("cm C:");
  lcd.print(cMesafe);
  lcd.print("cm  ");

  delay(300);
}