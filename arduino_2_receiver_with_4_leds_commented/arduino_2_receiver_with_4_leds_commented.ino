/*
  arduino_2_receiver_with_comments
  תפקיד הקובץ:
  זהו הקוד של יחידת המקלט.
  היחידה מקבלת הודעות RF 433MHz מהכספת, מפענחת אותן,
  מציגה מצב במסך LCD, מפעילה באזר במקרה של נעילה,
  ושולטת בארבעה לדים מקומיים: ירוק, אדום, צהוב וכחול.
  מצבי הלדים מתקבלים מיחידת הכספת באמצעות הודעות RF.
*/

#include <Wire.h>               // ספרייה לתקשורת I2C. משמשת למסך ה-LCD.
#include <LiquidCrystal_I2C.h>  // ספרייה לשליטה במסך LCD דרך I2C.
#include <RCSwitch.h>           // ספרייה לקבלת הודעות RF 433MHz.

// יצירת אובייקט LCD בכתובת I2C 0x27, עם 16 תווים בכל שורה ו-2 שורות.
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ---------------- RF 433 RX ----------------
// הפין שאליו מחובר מקלט ה-RF.
// בארדואינו Nano/Uno עדיף להשתמש ב-D2 או D3 כי אלה פינים שתומכים בפסיקה חיצונית.
const int RF_RX_PIN = 2;

// יצירת אובייקט RCSwitch לקבלת שידורי RF.
RCSwitch rf433 = RCSwitch();

// ---------------- LEDs ----------------
// לכל LED יש לחבר נגד נפרד של 220-330 אוהם בטור.
// הרגל הארוכה של ה-LED מתחברת דרך הנגד לפין, והרגל הקצרה ל-GND.
const int GREEN_LED_PIN  = 4; // ירוק: הכספת פתוחה.
const int RED_LED_PIN    = 5; // אדום: נעילה לאחר 3 ניסיונות שגויים.
const int YELLOW_LED_PIN = 6; // צהוב: מצב שינוי סיסמה.
const int BLUE_LED_PIN   = 7; // כחול: הכספת סגורה.

// ---------------- Buzzer ----------------
// חבר את + של הבאזר ל-D8 ואת - ל-GND.
const int BUZZER_PIN = 8;

// סוגי הודעות.
// הערכים חייבים להיות זהים לערכים שמוגדרים בקוד של ארדואינו 1.
const byte MSG_CLOSED        = 0; // הודעה: הכספת נסגרה.
const byte MSG_WRONG         = 1; // הודעה: סיסמה שגויה.
const byte MSG_LOCKED        = 2; // הודעה: הכספת ננעלה.
const byte MSG_OPENED        = 3; // הודעה: הכספת נפתחה.
const byte MSG_PASSWORD_MODE = 4; // הודעה: הכספת במצב שינוי סיסמה.

// פרטי הכספת שהמקלט אמור לקבל ממנה הודעות.
// אם מתקבלת הודעה עם מספר חדר/קומה/כספת אחרים, היא תיפסל.
const int EXPECTED_ROOM  = 203; // מספר חדר צפוי.
const int EXPECTED_FLOOR = 5;   // מספר קומה צפוי.
const int EXPECTED_SAFE  = 12;  // מספר כספת צפוי.

// שומר את ההודעה האחרונה שהתקבלה, כדי לסנן כפילויות.
unsigned long lastPayload = 0;

// שומר את זמן קבלת ההודעה האחרונה במילישניות.
unsigned long lastReceiveTime = 0;

// -------------------------------------------------
// LED and buzzer helpers
// פונקציות עזר ללדים, לבאזר ולתצוגה.
// -------------------------------------------------

// מכבה את כל ארבעת הלדים.
void turnOffAllLEDs() {
  digitalWrite(GREEN_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, LOW);
  digitalWrite(YELLOW_LED_PIN, LOW);
  digitalWrite(BLUE_LED_PIN, LOW);
}

// מצב כספת פתוחה: רק הלד הירוק דולק.
void showOpenLED() {
  turnOffAllLEDs();
  digitalWrite(GREEN_LED_PIN, HIGH);
}

// מצב כספת סגורה: רק הלד הכחול דולק.
void showClosedLED() {
  turnOffAllLEDs();
  digitalWrite(BLUE_LED_PIN, HIGH);
}

// מצב שינוי סיסמה: רק הלד הצהוב דולק.
void showPasswordModeLED() {
  turnOffAllLEDs();
  digitalWrite(YELLOW_LED_PIN, HIGH);
}

// מפעילה 3 צפצופים ובמקביל מהבהבת את הלד האדום 3 פעמים.
// בסיום שלושת הצפצופים הלד האדום נשאר דולק קבוע.
void beepSafeLocked() {
  // מכבה את שאר הלדים לפני חיווי הנעילה.
  turnOffAllLEDs();

  for (int i = 0; i < 3; i++) {
    // מדליק את הלד האדום ומפעיל את הבאזר באותו זמן.
    digitalWrite(RED_LED_PIN, HIGH);
    tone(BUZZER_PIN, 1000);

    // משאיר את הצפצוף ואת הלד דולקים למשך 250 מילישניות.
    delay(250);

    // מכבה את הבאזר ואת הלד יחד.
    noTone(BUZZER_PIN);
    digitalWrite(RED_LED_PIN, LOW);

    // הפסקה של 200 מילישניות בין צפצופים.
    delay(200);
  }

  // לאחר שלושת ההבהובים, הלד האדום נשאר דולק קבוע.
  digitalWrite(RED_LED_PIN, HIGH);
}

// מקצרת מחרוזת לאורך של עד 16 תווים כדי שתתאים למסך LCD 16x2.
String fit16(String text) {
  // אם הטקסט ארוך מ-16 תווים, מחזירים רק את 16 התווים הראשונים.
  if (text.length() > 16) {
    return text.substring(0, 16);
  }

  // אם הטקסט כבר מתאים למסך, מחזירים אותו כמו שהוא.
  return text;
}

// מציגה שתי שורות סטטוס במסך.
void showStatus(String line1, String line2) {
  // מנקה את המסך לפני כתיבה חדשה.
  lcd.clear();

  // מעבר לשורה הראשונה.
  lcd.setCursor(0, 0);

  // הדפסת שורה ראשונה, אחרי קיצור ל-16 תווים אם צריך.
  lcd.print(fit16(line1));

  // מעבר לשורה השנייה.
  lcd.setCursor(0, 1);

  // הדפסת שורה שנייה, אחרי קיצור ל-16 תווים אם צריך.
  lcd.print(fit16(line2));
}

// מציגה מסך המתנה לקבלת הודעת RF.
void showWaitingScreen() {
  // משתמשת בפונקציית showStatus כדי להציג שהמקלט מוכן וממתין.
  showStatus("Receiver ready", "Waiting RF...");
}

// בונה שורת מיקום קצרה לתצוגה במסך.
String buildLocationLine(int roomNumber, int floorNumber, int safeNumber) {
  // מחזירה טקסט בסגנון R203 F5 S12.
  return "R" + String(roomNumber) + " F" + String(floorNumber) + " S" + String(safeNumber);
}

// מפענחת את ה-payload שהגיע מהמשדר.
// הפרמטרים עם & הם משתנים שיוחזרו החוצה מהפונקציה.
// הפונקציה מחזירה true אם ההודעה תקינה, ו-false אם היא רעש או לא שייכת לכספת הזאת.
bool decodePayload(unsigned long payload, byte &eventType, byte &attemptsLeft,
                   int &floorNumber, int &roomNumber, int &safeNumber) {
  // קורא את הביטים 0-2: סוג האירוע.
  eventType    =  payload        & 0x07;

  // מזיז ימינה 3 ביטים ואז קורא 2 ביטים: מספר ניסיונות שנותרו.
  attemptsLeft = (payload >> 3)  & 0x03;

  // מזיז ימינה 5 ביטים ואז קורא 5 ביטים: מספר קומה.
  floorNumber  = (payload >> 5)  & 0x1F;

  // מזיז ימינה 10 ביטים ואז קורא 10 ביטים: מספר חדר.
  roomNumber   = (payload >> 10) & 0x03FF;

  // מזיז ימינה 20 ביטים ואז קורא 10 ביטים: מספר כספת.
  safeNumber   = (payload >> 20) & 0x03FF;

  // בדיקת סוג הודעה.
  // אם סוג ההודעה לא אחד מהסוגים המוכרים, ההודעה לא תקינה.
  if (eventType != MSG_CLOSED        &&
      eventType != MSG_WRONG         &&
      eventType != MSG_LOCKED        &&
      eventType != MSG_OPENED        &&
      eventType != MSG_PASSWORD_MODE) {
    return false;
  }

  // בדיקת פרטי הכספת.
  // זה מסנן רעשים או הודעות מכספות אחרות.
  if (roomNumber != EXPECTED_ROOM ||
      floorNumber != EXPECTED_FLOOR ||
      safeNumber != EXPECTED_SAFE) {
    return false;
  }

  // אם כל הבדיקות עברו, ההודעה תקינה.
  return true;
}

// מציגה על המסך את האירוע שהתקבל ומדפיסה פירוט ל-Serial Monitor.
void showEvent(byte eventType, byte attemptsLeft, int roomNumber, int floorNumber, int safeNumber) {
  // line1 תכיל את סוג האירוע.
  String line1;

  // line2 תכיל את פרטי המיקום של הכספת.
  String line2 = buildLocationLine(roomNumber, floorNumber, safeNumber);

  // אם התקבלה הודעה על סיסמה שגויה.
  if (eventType == MSG_WRONG) {
    // בניית הודעה שמציגה כמה ניסיונות נשארו.
    line1 = "Wrong left:" + String(attemptsLeft);

    // הצגת ההודעה במסך.
    showStatus(line1, line2);
  }
  // אם התקבלה הודעה שהכספת נפתחה.
  else if (eventType == MSG_OPENED) {
    line1 = "SAFE OPENED";
    showStatus(line1, line2);

    // כספת פתוחה: מדליק ירוק ומכבה את שאר הלדים.
    showOpenLED();
  }
  // אם התקבלה הודעה שהכספת נסגרה.
  else if (eventType == MSG_CLOSED) {
    line1 = "SAFE CLOSED";
    showStatus(line1, line2);

    // כספת סגורה: מדליק כחול ומכבה את שאר הלדים.
    showClosedLED();

    // מציג את הודעת הסגירה 2 שניות.
    delay(2000);

    // חוזר למסך המתנה.
    showWaitingScreen();
  }
  // אם התקבלה הודעה שהכספת ננעלה.
  else if (eventType == MSG_LOCKED) {
    line1 = "SAFE LOCKED";
    showStatus(line1, line2);

    // מפעיל 3 צפצופים, מהבהב אדום 3 פעמים
    // ומשאיר את האדום דולק בסיום.
    beepSafeLocked();
  }
  // אם התקבלה הודעה על כניסה למצב שינוי סיסמה.
  else if (eventType == MSG_PASSWORD_MODE) {
    line1 = "PASSWORD EDIT";
    showStatus(line1, line2);

    // מצב שינוי סיסמה: מדליק צהוב ומכבה את שאר הלדים.
    showPasswordModeLED();
  }
  // מצב הגנה: אם האירוע לא מזוהה.
  else {
    showStatus("Unknown event", "Bad payload");
    return;
  }

  // הדפסת מידע מפורט ל-Serial Monitor לצורך בדיקה ודיבוג.
  Serial.println("=== RF MESSAGE RECEIVED ===");
  Serial.print("Event: ");

  // הדפסה שונה לפי סוג האירוע.
  if (eventType == MSG_WRONG) {
    Serial.println("WRONG PASSWORD");
    Serial.print("Attempts left: ");
    Serial.println(attemptsLeft);
  } else if (eventType == MSG_OPENED) {
    Serial.println("SAFE OPENED");
  } else if (eventType == MSG_CLOSED) {
    Serial.println("SAFE CLOSED");
  } else if (eventType == MSG_LOCKED) {
    Serial.println("SAFE LOCKED");
  } else if (eventType == MSG_PASSWORD_MODE) {
    Serial.println("PASSWORD CHANGE MODE");
  }

  // הדפסת פרטי מיקום הכספת.
  Serial.print("Room: ");
  Serial.println(roomNumber);
  Serial.print("Floor: ");
  Serial.println(floorNumber);
  Serial.print("Safe: ");
  Serial.println(safeNumber);
  Serial.println("===========================");
}

// setup רצה פעם אחת כאשר הארדואינו נדלק או מאתחלים אותו.
void setup() {
  // פתיחת תקשורת Serial במהירות 9600 baud לצורך בדיקות.
  Serial.begin(9600);

  // הגדרת ארבעת פיני הלדים כיציאות.
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(YELLOW_LED_PIN, OUTPUT);
  pinMode(BLUE_LED_PIN, OUTPUT);

  // הגדרת פין הבאזר כיציאה.
  pinMode(BUZZER_PIN, OUTPUT);

  // מצב התחלתי: הכספת ננעלת בעת הפעלת יחידת הכספת,
  // לכן הלד הכחול דולק כברירת מחדל.
  showClosedLED();

  // אתחול מסך ה-LCD.
  lcd.init();

  // הדלקת תאורת הרקע של המסך.
  lcd.backlight();

  // הצגת הודעת התחלה.
  showStatus("Receiver ready", "Starting...");

  // הפעלת מקלט RF.
  // digitalPinToInterrupt ממיר מספר פין למספר פסיקה מתאים.
  // הספרייה משתמשת בפסיקה כדי לזהות שידורי RF שמגיעים.
  rf433.enableReceive(digitalPinToInterrupt(RF_RX_PIN));

  // השהייה קצרה כדי שהמשתמש יראה את הודעת ההתחלה.
  delay(1000);

  // מעבר למסך המתנה לקבלת שידור RF.
  showWaitingScreen();
}

// loop רצה שוב ושוב כל עוד הארדואינו עובד.
void loop() {
  // בודק האם התקבלה הודעת RF חדשה.
  if (rf433.available()) {
    // קורא את הערך שהתקבל מהמקלט.
    unsigned long payload = rf433.getReceivedValue();

    // קורא כמה ביטים התקבלו בהודעה.
    unsigned int bitLength = rf433.getReceivedBitlength();

    // מאפס את דגל הזמינות כדי שהספרייה תהיה מוכנה להודעה הבאה.
    rf433.resetAvailable();

    // אצלך המשדר שולח 32 ביט, לכן כל דבר אחר נפסל.
    // payload == 0 בדרך כלל מצביע על קליטה לא תקינה.
    if (payload == 0 || bitLength != 32) {
      return;
    }

    // סינון כפילויות בגלל שהמשדר שולח את אותה הודעה כמה פעמים.
    // אם אותה הודעה הגיעה שוב בתוך פחות מ-1.5 שניות, מתעלמים ממנה.
    if (payload == lastPayload && (millis() - lastReceiveTime) < 1500) {
      return;
    }

    // שומר את ההודעה האחרונה.
    lastPayload = payload;

    // שומר את זמן קבלת ההודעה האחרונה.
    lastReceiveTime = millis();

    // משתנים שאליהם decodePayload יכניס את המידע המפוענח.
    byte eventType;
    byte attemptsLeft;
    int floorNumber;
    int roomNumber;
    int safeNumber;

    // מנסה לפענח את ההודעה.
    if (decodePayload(payload, eventType, attemptsLeft, floorNumber, roomNumber, safeNumber)) {
      // אם ההודעה תקינה, מציגים את האירוע.
      showEvent(eventType, attemptsLeft, roomNumber, floorNumber, safeNumber);
    } else {
      // אם ההודעה לא תקינה או לא שייכת לכספת הזאת, מתעלמים ומדפיסים הודעה לסריאל.
      Serial.println("Ignored RF noise / invalid payload");
    }
  }
}
