/*
  arduino_1_safe_with_comments
  תפקיד הקובץ:
  זהו הקוד של יחידת הכספת.
  היחידה קוראת מקשים ממקלדת 4x4, בודקת סיסמה, פותחת/נועלת סרוו,
  שומרת סיסמה בזיכרון EEPROM, ושולחת הודעות RF 433MHz ליחידה השנייה.
  בנוסף, היחידה שולטת בארבעה לדים מקומיים: ירוק, אדום, צהוב וכחול,
  ושולחת למקלט את אותם מצבים כדי שגם הלדים ביחידת המקלט יתעדכנו.
*/

#include <Wire.h>               // ספרייה לתקשורת I2C. משמשת את מסך ה-LCD עם מודול I2C.
#include <LiquidCrystal_I2C.h>  // ספרייה לשליטה במסך LCD דרך I2C.
#include <EEPROM.h>             // ספרייה לשמירה וקריאה של מידע מהזיכרון הקבוע של הארדואינו.
#include <Servo.h>              // ספרייה לשליטה במנוע סרוו.
#include <RCSwitch.h>           // ספרייה לשליחה/קבלה של הודעות RF 433MHz.

// יצירת אובייקט למסך LCD.
// 0x27 היא כתובת ה-I2C של המסך.
// 16, 2 אומר: מסך של 16 תווים בכל שורה ו-2 שורות.
// אם המסך לא עובד, ייתכן שהכתובת היא 0x3F במקום 0x27.
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ---------------- RF 433 TX ----------------
// קביעת הפין הדיגיטלי שמחובר למשדר RF.
const int RF_TX_PIN = 10;

// יצירת אובייקט של ספריית RCSwitch לשליחת הודעות RF.
RCSwitch rf433 = RCSwitch();

// פרטי מיקום הכספת.
// הנתונים האלה נשלחים למקלט כדי שהמקלט ידע מאיזו כספת הגיעה ההודעה.
const int ROOM_NUMBER = 203;  // מספר חדר.
const int FLOOR_NUMBER = 5;   // מספר קומה.
const int SAFE_NUMBER = 12;   // מספר כספת.

// סוגי הודעות שנשלחות ליחידה השנייה.
// כל הודעה מקבלת מספר קטן, כדי שיהיה קל לדחוס אותה לתוך payload אחד.
const byte MSG_CLOSED = 0;         // הודעה: הכספת נסגרה.
const byte MSG_WRONG = 1;          // הודעה: הוזנה סיסמה שגויה.
const byte MSG_LOCKED = 2;         // הודעה: הכספת ננעלה אחרי יותר מדי ניסיונות.
const byte MSG_OPENED = 3;         // הודעה: הכספת נפתחה בהצלחה.
const byte MSG_PASSWORD_MODE = 4;  // הודעה: המשתמש נכנס למצב שינוי סיסמה.

// ---------------- Servo ----------------
// הפין שאליו מחובר חוט האות של הסרוו.
const int SERVO_PIN = 12;

// הזווית של הסרוו כשהכספת נעולה.
const int SERVO_LOCKED_ANGLE = 0;

// הזווית של הסרוו כשהכספת פתוחה.
const int SERVO_OPEN_ANGLE = 90;

// יצירת אובייקט סרוו לשליטה במנעול.
Servo safeServo;

// משתנה ששומר האם הכספת פתוחה כרגע.
// false = סגורה, true = פתוחה.
bool safeIsOpen = false;

// ---------------- LEDs ----------------
// הפינים האנלוגיים A0-A3 משמשים כאן כיציאות דיגיטליות רגילות.
// אין להשתמש ב-A4 וב-A5, משום שהם משמשים לתקשורת I2C של מסך ה-LCD.
// לכל LED יש לחבר נגד נפרד של 220-330 אוהם בטור.
const int GREEN_LED_PIN = A0;   // ירוק: הכספת פתוחה.
const int RED_LED_PIN = A1;     // אדום: הכספת ננעלה לאחר 3 טעויות.
const int YELLOW_LED_PIN = A2;  // צהוב: מצב שינוי סיסמה.
const int BLUE_LED_PIN = A3;    // כחול: הכספת סגורה.

// ---------------- Keypad ----------------
// מערך הפינים של השורות במקלדת 4x4.
int rowPins[4] = { 9, 8, 7, 6 };

// מערך הפינים של העמודות במקלדת 4x4.
int colPins[4] = { 5, 4, 3, 2 };

// מיפוי המקשים במקלדת.
// כל תא במערך מתאים לשילוב של שורה ועמודה.
char keys[4][4] = {
  { '1', '2', '3', 'A' },
  { '4', '5', '6', 'B' },
  { '7', '8', '9', 'C' },
  { '*', '0', '#', 'D' }
};

// ---------------- Settings ----------------
// אורך מקסימלי של סיסמה.
const byte MAX_PASSWORD_LEN = 8;

// מספר ניסיונות שגויים מותר לפני נעילה מלאה.
const int MAX_WRONG_ATTEMPTS = 3;

// ---------------- EEPROM layout ----------------
// כתובת 0 ב-EEPROM שומרת את אורך הסיסמה.
const int EEPROM_LEN_ADDR = 0;

// מכתובת 1 והלאה נשמרים תווי הסיסמה עצמה.
const int EEPROM_DATA_ADDR = 1;

// הסיסמה שנקראה מה-EEPROM ונשמרת בזיכרון העבודה.
String savedPassword = "";

// מה שהמשתמש מקליד כרגע במקלדת.
String inputBuffer = "";

// סיסמה חדשה זמנית בזמן תהליך שינוי סיסמה.
String tempNewPassword = "";

// מונה ניסיונות שגויים.
int wrongAttempts = 0;

// enum הוא טיפוס שמגדיר רשימת מצבים ברורה למערכת.
// במקום להשתמש במספרים לא מובנים, משתמשים בשמות מצבים.
enum State {
  HOME,                  // מצב בית: תפריט ראשי.
  ENTER_PASSWORD,        // מצב הכנסת סיסמה לפתיחה.
  VERIFY_OLD_PASSWORD,   // מצב אימות סיסמה ישנה לפני שינוי סיסמה.
  SET_NEW_PASSWORD,      // מצב הכנסת סיסמה חדשה.
  CONFIRM_NEW_PASSWORD,  // מצב אישור הסיסמה החדשה.
  LOCKED                 // מצב נעילה מלאה אחרי 3 טעויות.
};

// המשתנה ששומר את המצב הנוכחי של המערכת.
// בהתחלה המערכת נמצאת במסך הבית.
State currentState = HOME;

// הצהרה מוקדמת, משום שפונקציות שמופיעות בהמשך קוראות ל-showHome
// לפני שהמימוש המלא שלה מופיע בקובץ.
void showHome();

// -------------------------------------------------
// RF helpers
// פונקציות עזר לשידור RF.
// buildPayload מקודדת כמה נתונים למספר unsigned long אחד.
// חלוקת הביטים:
// bits 0-2   = event type (3 ביטים, כדי לאפשר גם מצב שינוי סיסמה)
// bits 3-4   = attempts left
// bits 5-9   = floor   (0..31)
// bits 10-19 = room    (0..1023)
// bits 20-29 = safe    (0..1023)
// -------------------------------------------------
unsigned long buildPayload(byte eventType, byte attemptsLeft) {
  // payload הוא המספר הסופי שיישלח ב-RF.
  unsigned long payload = 0;

  // eventType & 0x07 שומר 3 ביטים נמוכים של סוג האירוע.
  // |= מכניס את הביטים האלה לתוך payload בלי למחוק ביטים אחרים.
  payload |= (unsigned long)(eventType & 0x07);

  // attemptsLeft & 0x03 שומר 2 ביטים של מספר ניסיונות שנשארו.
  // << 3 מזיז את הערך שמאלה כדי שייכנס לביטים 3-4.
  payload |= ((unsigned long)(attemptsLeft & 0x03) << 3);

  // FLOOR_NUMBER & 0x1F שומר עד 5 ביטים של מספר קומה.
  // << 5 מזיז את הקומה לביטים 5-9.
  payload |= ((unsigned long)(FLOOR_NUMBER & 0x1F) << 5);

  // ROOM_NUMBER & 0x03FF שומר עד 10 ביטים של מספר חדר.
  // << 10 מזיז את החדר לביטים 10-19.
  payload |= ((unsigned long)(ROOM_NUMBER & 0x03FF) << 10);

  // SAFE_NUMBER & 0x03FF שומר עד 10 ביטים של מספר כספת.
  // << 20 מזיז את מספר הכספת לביטים 20-29.
  payload |= ((unsigned long)(SAFE_NUMBER & 0x03FF) << 20);

  // החזרת המספר המקודד כדי שאפשר יהיה לשדר אותו.
  return payload;
}

// פונקציה ששולחת אירוע RF ליחידת המקלט.
void sendRFEvent(byte eventType, byte attemptsLeft) {
  // בונה את ה-payload לפי סוג האירוע ומספר הניסיונות שנשארו.
  unsigned long payload = buildPayload(eventType, attemptsLeft);

  // הדפסה לסריאל לצורך בדיקה ודיבוג.
  Serial.print("Sending RF payload: ");
  Serial.println(payload);

  // שליחת אותה הודעה 4 פעמים כדי להגדיל אמינות קליטה.
  for (int i = 0; i < 4; i++) {
    // שליחת payload באורך 32 ביט.
    rf433.send(payload, 32);

    // השהייה קצרה בין שידורים כדי שלא יהיו שידורים צמודים מדי.
    delay(40);
  }
}

// בודקת האם מצב המערכת הנוכחי הוא חלק מתהליך שינוי הסיסמה.
bool isPasswordChangeState(State state) {
  return state == VERIFY_OLD_PASSWORD || state == SET_NEW_PASSWORD || state == CONFIRM_NEW_PASSWORD;
}

// שולחת למקלט את מצב הדלת הנוכחי.
// משתמשים בה כאשר יוצאים ממצב שינוי סיסמה, כדי לכבות את הלד הצהוב
// ולהחזיר את הלד הירוק או הכחול בהתאם למצב הכספת.
void sendCurrentSafeState() {
  if (safeIsOpen) {
    sendRFEvent(MSG_OPENED, MAX_WRONG_ATTEMPTS);
  } else {
    sendRFEvent(MSG_CLOSED, MAX_WRONG_ATTEMPTS);
  }
}

// -------------------------------------------------
// Local LED helpers
// פונקציות לשליטה בארבעת הלדים שמחוברים ליחידת הכספת.
// -------------------------------------------------

// מכבה את כל ארבעת הלדים.
void turnOffAllLEDs() {
  digitalWrite(GREEN_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, LOW);
  digitalWrite(YELLOW_LED_PIN, LOW);
  digitalWrite(BLUE_LED_PIN, LOW);
}

// מצב כספת פתוחה: רק הלד הירוק דולק.
void showSafeOpenLED() {
  turnOffAllLEDs();
  digitalWrite(GREEN_LED_PIN, HIGH);
}

// מצב כספת סגורה: רק הלד הכחול דולק.
void showSafeClosedLED() {
  turnOffAllLEDs();
  digitalWrite(BLUE_LED_PIN, HIGH);
}

// מצב שינוי סיסמה: רק הלד הצהוב דולק.
void showPasswordChangeLED() {
  turnOffAllLEDs();
  digitalWrite(YELLOW_LED_PIN, HIGH);
}

// מצב נעילה לאחר 3 טעויות:
// הלד האדום מהבהב 3 פעמים ובסיום נשאר דולק קבוע.
// הבאזר נמצא ביחידת המקלט, ושם הלד האדום מהבהב בדיוק יחד איתו.
void showLockedLED() {
  turnOffAllLEDs();

  for (int i = 0; i < 3; i++) {
    digitalWrite(RED_LED_PIN, HIGH);
    delay(250);

    digitalWrite(RED_LED_PIN, LOW);
    delay(200);
  }

  // לאחר שלושת ההבהובים, האדום נשאר דולק.
  digitalWrite(RED_LED_PIN, HIGH);
}

// מחזירה את חיווי הלדים למצב הפיזי הנוכחי של הדלת.
// אם הכספת פתוחה - ירוק; אם היא סגורה - כחול.
void restoreSafeStatusLED() {
  if (safeIsOpen) {
    showSafeOpenLED();
  } else {
    showSafeClosedLED();
  }
}

// -------------------------------------------------
// Servo
// פונקציות לשליטה במנעול דרך סרוו.
// -------------------------------------------------

// נועלת את הדלת על ידי הזזת הסרוו לזווית הנעילה.
void lockDoor() {
  // שולח לסרוו פקודה לזוז לזווית נעולה.
  safeServo.write(SERVO_LOCKED_ANGLE);

  // מחכה חצי שנייה כדי לתת לסרוו זמן להגיע לזווית.
  delay(500);

  // מעדכן בתוכנה שהכספת סגורה.
  safeIsOpen = false;

  // מדליק את הלד הכחול ומכבה את שאר הלדים.
  showSafeClosedLED();
}

// פותחת את הדלת על ידי הזזת הסרוו לזווית הפתיחה.
void openDoor() {
  // שולח לסרוו פקודה לזוז לזווית פתוחה.
  safeServo.write(SERVO_OPEN_ANGLE);

  // מחכה חצי שנייה כדי לתת לסרוו זמן להגיע לזווית.
  delay(500);

  // מעדכן בתוכנה שהכספת פתוחה.
  safeIsOpen = true;

  // מדליק את הלד הירוק ומכבה את שאר הלדים.
  showSafeOpenLED();
}

// פונקציה לסגירה ידנית של הכספת בלחיצה על C.
void closeSafeManually() {
  // מנקה את המסך לפני הצגת הודעה חדשה.
  lcd.clear();

  // אם הכספת פתוחה, צריך לנעול אותה.
  if (safeIsOpen) {
    // סוגר את מנעול הסרוו.
    lockDoor();

    // מציב את הסמן בשורה הראשונה, עמודה 0.
    lcd.setCursor(0, 0);

    // מדפיס הודעה בשורה הראשונה.
    lcd.print("Safe closed");

    // מציב את הסמן בשורה השנייה, עמודה 0.
    lcd.setCursor(0, 1);

    // מדפיס הודעה בשורה השנייה.
    lcd.print("Manually");
  } else {
    // אם הכספת כבר סגורה, רק מציגים הודעה מתאימה.
    lcd.setCursor(0, 0);
    lcd.print("Safe already");
    lcd.setCursor(0, 1);
    lcd.print("closed");
  }

  // שולח בכל מקרה הודעת CLOSED.
  // כך גם יציאה ממצב שינוי סיסמה באמצעות C תכבה את הלד הצהוב
  // ותדליק את הלד הכחול ביחידת המקלט.
  sendRFEvent(MSG_CLOSED, MAX_WRONG_ATTEMPTS);

  // משאיר את ההודעה על המסך 1.2 שניות.
  delay(1200);

  // חוזר למסך הבית.
  showHome();
}

// -------------------------------------------------
// EEPROM
// פונקציות לשמירה וקריאה של סיסמה מהזיכרון הקבוע.
// -------------------------------------------------

// בודקת האם מחרוזת יכולה להיות סיסמה תקינה.
bool isValidPasswordString(String s) {
  // אם אורך הסיסמה קטן מ-4 או גדול מהמקסימום, הסיסמה לא תקינה.
  if (s.length() < 4 || s.length() > MAX_PASSWORD_LEN) {
    return false;
  }

  // מעבר על כל התווים בסיסמה.
  for (int i = 0; i < s.length(); i++) {
    // אם אחד התווים אינו ספרה בין '0' ל-'9', הסיסמה לא תקינה.
    if (s[i] < '0' || s[i] > '9') {
      return false;
    }
  }

  // אם עברנו את כל הבדיקות, הסיסמה תקינה.
  return true;
}

// שומרת סיסמה חדשה בתוך EEPROM.
void savePasswordToEEPROM(String pass) {
  // שומר את אורך הסיסמה במשתנה byte.
  byte len = pass.length();

  // שומר את אורך הסיסמה בכתובת הראשונה.
  // EEPROM.update כותב רק אם הערך השתנה, וכך שומר על אורך חיי EEPROM.
  EEPROM.update(EEPROM_LEN_ADDR, len);

  // עובר על כל המקומות שהוקצו לסיסמה.
  for (int i = 0; i < MAX_PASSWORD_LEN; i++) {
    // אם עדיין יש תו בסיסמה, שומרים אותו.
    if (i < len) {
      EEPROM.update(EEPROM_DATA_ADDR + i, pass[i]);
    } else {
      // אם הסיסמה קצרה מהמקסימום, מנקים את שאר התאים על ידי כתיבת 0.
      EEPROM.update(EEPROM_DATA_ADDR + i, 0);
    }
  }
}

// קוראת את הסיסמה מה-EEPROM.
String loadPasswordFromEEPROM() {
  // קורא את אורך הסיסמה מהכתובת הראשונה.
  byte len = EEPROM.read(EEPROM_LEN_ADDR);

  // אם האורך לא הגיוני, מחזירים סיסמת ברירת מחדל.
  if (len < 4 || len > MAX_PASSWORD_LEN) {
    return "1234";
  }

  // מחרוזת ריקה שאליה נבנה את הסיסמה מהזיכרון.
  String pass = "";

  // קורא תו אחרי תו לפי האורך שנשמר.
  for (int i = 0; i < len; i++) {
    // קריאת תו אחד מה-EEPROM.
    char c = EEPROM.read(EEPROM_DATA_ADDR + i);

    // אם התו שנקרא אינו ספרה, הסיסמה בזיכרון לא תקינה.
    if (c < '0' || c > '9') {
      return "1234";
    }

    // מוסיף את התו לסיסמה שנבנית.
    pass += c;
  }

  // בדיקה נוספת שכל הסיסמה תקינה.
  if (!isValidPasswordString(pass)) {
    return "1234";
  }

  // מחזיר את הסיסמה שנקראה בהצלחה מה-EEPROM.
  return pass;
}

// -------------------------------------------------
// Keypad scan
// פונקציה לסריקת מקלדת 4x4.
// הרעיון: מורידים בכל פעם שורה אחת ל-LOW ובודקים איזו עמודה גם LOW.
// -------------------------------------------------
char readKeypad() {
  // static אומר שהמשתנה שומר את הערך שלו גם בין קריאות לפונקציה.
  // הוא משמש כדי לא לקרוא את אותו מקש שוב ושוב בזמן שהוא עדיין לחוץ.
  static char lastKey = '\0';

  // המשתנה שיחזיק את המקש שנמצא בסריקה הנוכחית.
  char currentKey = '\0';

  // מעבר על כל השורות במקלדת.
  for (int row = 0; row < 4; row++) {
    // לפני בחירת שורה, מעלים את כל השורות ל-HIGH.
    for (int i = 0; i < 4; i++) {
      digitalWrite(rowPins[i], HIGH);
    }

    // מורידים רק את השורה הנוכחית ל-LOW כדי לבדוק אותה.
    digitalWrite(rowPins[row], LOW);

    // מעבר על כל העמודות במקלדת.
    for (int col = 0; col < 4; col++) {
      // אם עמודה נקראת LOW, סימן שנלחץ מקש בשורה ובעמודה האלה.
      if (digitalRead(colPins[col]) == LOW) {
        // לפי השורה והעמודה מוצאים איזה מקש נלחץ.
        currentKey = keys[row][col];
      }
    }
  }

  // אם נמצא מקש חדש, ורק עכשיו התחילה הלחיצה, מחזירים אותו.
  if (currentKey != '\0' && lastKey == '\0') {
    // השהייה קצרה נגד רעידות מכניות של המקש, נקרא debounce.
    delay(5);

    // שומר את המקש האחרון כדי לא להחזיר אותו שוב בלולאה הבאה.
    lastKey = currentKey;

    // מחזיר את המקש שנלחץ.
    return currentKey;
  }

  // אם אין מקש לחוץ, מאפסים את lastKey כדי לאפשר קריאה של לחיצה חדשה בעתיד.
  if (currentKey == '\0') {
    lastKey = '\0';
  }

  // אם לא נלחץ מקש חדש, מחזירים תו ריק.
  return '\0';
}

// -------------------------------------------------
// LCD helpers
// פונקציות עזר להצגת הודעות במסך.
// -------------------------------------------------

// מציגה שתי שורות על המסך ומחכה פרק זמן מסוים.
void showMessage(String line1, String line2, int waitMs) {
  // ניקוי המסך.
  lcd.clear();

  // מעבר לשורה הראשונה.
  lcd.setCursor(0, 0);

  // הדפסת השורה הראשונה.
  lcd.print(line1);

  // מעבר לשורה השנייה.
  lcd.setCursor(0, 1);

  // הדפסת השורה השנייה.
  lcd.print(line2);

  // השארת ההודעה על המסך למשך waitMs מילישניות.
  delay(waitMs);
}

// מציגה את מסך הבית של הכספת.
void showHome() {
  // מעדכן את מצב המערכת למסך הבית.
  currentState = HOME;

  // מנקה את מה שהמשתמש הקליד עד עכשיו.
  inputBuffer = "";

  // ניקוי המסך.
  lcd.clear();

  // שורה ראשונה: הסבר על A ו-B.
  lcd.setCursor(0, 0);
  lcd.print("A:Open B:Edit");

  // שורה שנייה: הסבר על C, # ו-D.
  lcd.setCursor(0, 1);
  lcd.print("C:Cls #OK D:back");

  // ביציאה מתהליך שינוי סיסמה, מחזירים את החיווי למצב הדלת:
  // ירוק כשהכספת פתוחה או כחול כשהיא סגורה.
  restoreSafeStatusLED();
}

// מחזירה כותרת מתאימה למסך לפי המצב הנוכחי.
String getStateTitle() {
  // בודקת את currentState ומחזירה טקסט מתאים.
  switch (currentState) {
    case ENTER_PASSWORD: return "Enter password";      // מצב פתיחה: מבקש סיסמה.
    case VERIFY_OLD_PASSWORD: return "Old password";   // מצב שינוי סיסמה: מבקש סיסמה ישנה.
    case SET_NEW_PASSWORD: return "New password";      // מבקש להקליד סיסמה חדשה.
    case CONFIRM_NEW_PASSWORD: return "Confirm pass";  // מבקש לאשר את הסיסמה החדשה.
    default: return "";                                // בכל מצב אחר אין כותרת.
  }
}

// מציגה מסך הכנסת סיסמה עם כוכביות במקום הספרות.
void showInputScreen() {
  // ניקוי המסך.
  lcd.clear();

  // הדפסת כותרת מתאימה בשורה הראשונה.
  lcd.setCursor(0, 0);
  lcd.print(getStateTitle());

  // מעבר לשורה השנייה.
  lcd.setCursor(0, 1);

  // עבור כל תו שהמשתמש הקליד, מדפיסים כוכבית אחת.
  for (int i = 0; i < inputBuffer.length(); i++) {
    lcd.print('*');
  }
}

// -------------------------------------------------
// Safe state logic
// פונקציות שמטפלות במצבי הכספת: נעילה, טעות, פתיחה.
// -------------------------------------------------

// נועלת את הכספת באופן מלא אחרי יותר מדי טעויות.
void lockSafe() {
  // מעביר את המערכת למצב LOCKED.
  currentState = LOCKED;

  // נועל פיזית את הדלת עם הסרוו.
  lockDoor();

  // שולח הודעת נעילה ליחידה השנייה.
  // המקלט יצפצף 3 פעמים ויהבהב באדום במקביל.
  sendRFEvent(MSG_LOCKED, 0);

  // גם ביחידת הכספת האדום מהבהב 3 פעמים ונשאר דולק.
  showLockedLED();

  // מציג הודעת נעילה במסך.
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("SAFE LOCKED");
  lcd.setCursor(0, 1);
  lcd.print("RF alert sent");
}

// מטפלת במקרה שהמשתמש הכניס סיסמה שגויה.
void handleWrongPassword() {
  // זוכר האם הטעות התרחשה במהלך שינוי סיסמה.
  // במקרה כזה, אחרי הודעת השגיאה נחזיר את חיווי הלדים למצב פתוח/סגור.
  bool wasPasswordChange = isPasswordChangeState(currentState);

  // מגדילה את מונה הניסיונות השגויים ב-1.
  wrongAttempts++;

  // אם הגענו למספר המקסימלי של טעויות, נועלים את הכספת.
  if (wrongAttempts >= MAX_WRONG_ATTEMPTS) {
    lockSafe();
    return;
  }

  // מחשבת כמה ניסיונות נשארו.
  byte attemptsLeft = MAX_WRONG_ATTEMPTS - wrongAttempts;

  // שולח הודעת סיסמה שגויה ליחידה השנייה.
  sendRFEvent(MSG_WRONG, attemptsLeft);

  // בונה טקסט שמציג כמה ניסיונות נשארו.
  String leftMsg = "Left: " + String(attemptsLeft);

  // מציג הודעת שגיאה על המסך.
  showMessage("Wrong password", leftMsg, 1200);

  // חוזר למסך הבית.
  showHome();

  // אם הטעות הייתה במהלך שינוי סיסמה, מכבים את הצהוב
  // ומחזירים במקלט את חיווי מצב הדלת.
  if (wasPasswordChange) {
    sendCurrentSafeState();
  }
}

// פותחת את הכספת אחרי שהסיסמה נכונה.
void openSafe() {
  // איפוס מונה הטעויות כי המשתמש הצליח להיכנס.
  wrongAttempts = 0;

  // שולח למקלט הודעה שהכספת נפתחה.
  sendRFEvent(MSG_OPENED, MAX_WRONG_ATTEMPTS);

  // מציג הודעת פתיחה במסך.
  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("Safe opened");
  lcd.setCursor(0, 1);
  lcd.print("Access granted");

  // פותח פיזית את הדלת עם הסרוו.
  openDoor();

  // חוזר למסך הבית.
  showHome();
}

// -------------------------------------------------
// Submit logic
// פונקציה שמופעלת כאשר המשתמש לוחץ על #.
// היא מחליטה מה לעשות לפי המצב הנוכחי.
// -------------------------------------------------
void processSubmit() {
  // בודקים באיזה מצב נמצאת המערכת.
  switch (currentState) {
    case ENTER_PASSWORD:
      // במצב פתיחה, משווים בין מה שהוקלד לבין הסיסמה השמורה.
      if (inputBuffer == savedPassword) {
        // אם הסיסמה נכונה, פותחים את הכספת.
        openSafe();
      } else {
        // אם הסיסמה לא נכונה, מטפלים בטעות.
        handleWrongPassword();
      }
      break;

    case VERIFY_OLD_PASSWORD:
      // לפני שינוי סיסמה, צריך לבדוק שהסיסמה הישנה נכונה.
      if (inputBuffer == savedPassword) {
        // אם הסיסמה הישנה נכונה, מאפסים טעויות ומתחילים תהליך סיסמה חדשה.
        wrongAttempts = 0;
        inputBuffer = "";
        currentState = SET_NEW_PASSWORD;
        showInputScreen();
      } else {
        // אם הסיסמה הישנה לא נכונה, זו טעות לכל דבר.
        handleWrongPassword();
      }
      break;

    case SET_NEW_PASSWORD:
      // בודקים האם הסיסמה החדשה תקינה: 4-8 ספרות בלבד.
      if (!isValidPasswordString(inputBuffer)) {
        // אם לא תקינה, מנקים קלט ומבקשים שוב.
        inputBuffer = "";
        showMessage("4-8 digits only", "Try again", 1400);
        currentState = SET_NEW_PASSWORD;
        showInputScreen();
      } else {
        // אם תקינה, שומרים אותה זמנית ועוברים למסך אישור.
        tempNewPassword = inputBuffer;
        inputBuffer = "";
        currentState = CONFIRM_NEW_PASSWORD;
        showInputScreen();
      }
      break;

    case CONFIRM_NEW_PASSWORD:
      // בודקים האם ההקלדה השנייה זהה לסיסמה החדשה הראשונה.
      if (inputBuffer == tempNewPassword) {
        // אם זהה, שומרים אותה כסיסמה החדשה.
        savedPassword = inputBuffer;

        // שומרים גם ב-EEPROM כדי שהסיסמה תישמר אחרי כיבוי.
        savePasswordToEEPROM(savedPassword);

        // מנקים משתנים זמניים.
        tempNewPassword = "";
        inputBuffer = "";
        wrongAttempts = 0;

        // מציגים הודעת הצלחה וחוזרים לבית.
        showMessage("Password saved", "Password updated", 1500);
        showHome();

        // תהליך שינוי הסיסמה הסתיים: מכבים את הצהוב
        // ומחזירים את חיווי הדלת לירוק או לכחול.
        sendCurrentSafeState();
      } else {
        // אם שתי ההקלדות לא זהות, מתחילים את תהליך הסיסמה החדשה מחדש.
        tempNewPassword = "";
        inputBuffer = "";
        showMessage("Not identical", "Start again", 1200);
        currentState = SET_NEW_PASSWORD;
        showInputScreen();
      }
      break;

    default:
      // אם לחצו # במצב שלא דורש אישור, לא עושים כלום.
      break;
  }
}

// -------------------------------------------------
// Setup / Loop
// setup רצה פעם אחת בהפעלה.
// loop רצה שוב ושוב כל עוד הארדואינו עובד.
// -------------------------------------------------
void setup() {
  // פתיחת תקשורת Serial במהירות 9600 baud לצורך הדפסות בדיקה.
  Serial.begin(9600);

  // הגדרת פיני השורות של המקלדת כיציאות.
  for (int i = 0; i < 4; i++) {
    pinMode(rowPins[i], OUTPUT);

    // בהתחלה כל השורות במצב HIGH.
    digitalWrite(rowPins[i], HIGH);
  }

  // הגדרת פיני העמודות של המקלדת ככניסות עם נגד Pull-Up פנימי.
  for (int i = 0; i < 4; i++) {
    pinMode(colPins[i], INPUT_PULLUP);
  }

  // הגדרת ארבעת פיני הלדים כיציאות.
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(YELLOW_LED_PIN, OUTPUT);
  pinMode(BLUE_LED_PIN, OUTPUT);

  // מתחילים כאשר כל הלדים כבויים.
  turnOffAllLEDs();

  // חיבור אובייקט הסרוו לפין המתאים.
  safeServo.attach(SERVO_PIN);

  // נועל את הדלת מיד בתחילת העבודה.
  // lockDoor תדליק גם את הלד הכחול.
  lockDoor();

  // אתחול מסך ה-LCD.
  lcd.init();

  // הדלקת תאורת הרקע של המסך.
  lcd.backlight();

  // הפעלת משדר RF על הפין שנבחר.
  rf433.enableTransmit(RF_TX_PIN);

  // הגדרת מספר שידורים חוזרים ברמת הספרייה.
  rf433.setRepeatTransmit(4);

  // קריאת הסיסמה מה-EEPROM.
  savedPassword = loadPasswordFromEEPROM();

  // אם מסיבה כלשהי הסיסמה שנקראה לא תקינה, חוזרים לברירת מחדל.
  if (!isValidPasswordString(savedPassword)) {
    savedPassword = "1234";
    savePasswordToEEPROM(savedPassword);
  }

  // הודעת פתיחה למשתמש.
  showMessage("Safe system", "RF TX ready", 1200);

  // מעבר למסך הבית.
  showHome();

  // הכספת ננעלת בזמן האתחול, לכן שולחים למקלט מצב CLOSED
  // כדי שהלד הכחול יידלק.
  sendCurrentSafeState();
}

void loop() {
  // אם המערכת במצב נעול לחלוטין, לא מגיבים יותר למקשים.
  if (currentState == LOCKED) {
    return;
  }

  // קוראים מקש מהמקלדת.
  char key = readKeypad();

  // אם לא נלחץ שום מקש, יוצאים מה-loop הנוכחי.
  if (key == '\0') {
    return;
  }

  // לחיצה על C סוגרת את הכספת ידנית.
  if (key == 'C') {
    closeSafeManually();
    return;
  }

  // אם אנחנו במסך הבית, רק A ו-B רלוונטיים.
  if (currentState == HOME) {
    // A = פתיחת כספת.
    if (key == 'A') {
      inputBuffer = "";
      currentState = ENTER_PASSWORD;
      showInputScreen();
    }
    // B = שינוי סיסמה.
    else if (key == 'B') {
      inputBuffer = "";
      currentState = VERIFY_OLD_PASSWORD;

      // מדליק את הלד הצהוב המקומי ומכבה את שאר הלדים.
      showPasswordChangeLED();

      // מודיע למקלט שנכנסנו למצב שינוי סיסמה.
      // המקלט ידליק את הלד הצהוב.
      sendRFEvent(MSG_PASSWORD_MODE, MAX_WRONG_ATTEMPTS);

      showInputScreen();
    }

    // אחרי טיפול במקשי הבית, יוצאים מה-loop.
    return;
  }

  // D מחזיר למסך הבית מכל מצב קלט.
  if (key == 'D') {
    // בודק לפני שינוי המצב האם יצאנו מתהליך שינוי סיסמה.
    bool wasPasswordChange = isPasswordChangeState(currentState);

    showHome();

    // ביציאה משינוי סיסמה, מכבים את הצהוב ומחזירים
    // את הלד הירוק או הכחול לפי מצב הדלת.
    if (wasPasswordChange) {
      sendCurrentSafeState();
    }

    return;
  }

  // * מנקה את הקלט הנוכחי.
  if (key == '*') {
    inputBuffer = "";
    showInputScreen();
    return;
  }

  // # מאשר את הקלט ומפעיל את processSubmit.
  if (key == '#') {
    processSubmit();
    return;
  }

  // אם נלחצה ספרה, מוסיפים אותה לסיסמה הנוכחית.
  if (key >= '0' && key <= '9') {
    // לא מאפשרים לעבור את האורך המקסימלי של הסיסמה.
    if (inputBuffer.length() < MAX_PASSWORD_LEN) {
      inputBuffer += key;
      showInputScreen();
    }
    return;
  }
}
