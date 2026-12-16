import Foundation

struct StarterPack: Identifiable {
    let id: String
    let lang: VocabLang
    let detail: String
    /// word, reading, meaning, example
    let entries: [(String, String, String, String)]
}

enum StarterPacks {
    static let all: [StarterPack] = [english, japanese, chinese, spanish]

    static let english = StarterPack(id: "영어 기초 40", lang: .en, detail: "수능·토익에 자주 나오는 기본 단어", entries: [
        ("abandon", "", "버리다, 포기하다", "He abandoned the plan."),
        ("ability", "", "능력", "She has the ability to learn fast."),
        ("achieve", "", "달성하다", "She achieved her goal."),
        ("adapt", "", "적응하다", "Animals adapt to their environment."),
        ("advantage", "", "이점, 장점", "Speed is an advantage."),
        ("ancient", "", "고대의", "We visited an ancient city."),
        ("anxious", "", "불안한", "I felt anxious before the test."),
        ("approach", "", "접근하다; 접근법", "Let's approach the problem step by step."),
        ("assume", "", "가정하다", "I assume you are hungry."),
        ("attitude", "", "태도", "A positive attitude helps."),
        ("benefit", "", "이익, 혜택", "Exercise has many benefits."),
        ("challenge", "", "도전", "This is a big challenge."),
        ("common", "", "흔한, 공통의", "It is a common mistake."),
        ("compare", "", "비교하다", "Compare the two answers."),
        ("confident", "", "자신 있는", "She is confident about the exam."),
        ("consider", "", "고려하다", "Please consider my offer."),
        ("create", "", "만들다, 창조하다", "Artists create new things."),
        ("decision", "", "결정", "It was a difficult decision."),
        ("develop", "", "발전시키다", "They develop new software."),
        ("efficient", "", "효율적인", "This machine is very efficient."),
        ("environment", "", "환경", "We must protect the environment."),
        ("essential", "", "필수적인", "Water is essential for life."),
        ("experience", "", "경험", "I have no experience in sales."),
        ("improve", "", "향상시키다", "I want to improve my English."),
        ("increase", "", "증가하다", "Prices increase every year."),
        ("influence", "", "영향", "Music has a strong influence on mood."),
        ("knowledge", "", "지식", "Knowledge is power."),
        ("maintain", "", "유지하다", "Maintain a healthy diet."),
        ("opportunity", "", "기회", "Don't miss this opportunity."),
        ("participate", "", "참여하다", "Everyone can participate."),
        ("prefer", "", "선호하다", "I prefer tea to coffee."),
        ("prevent", "", "막다, 예방하다", "Washing hands prevents illness."),
        ("produce", "", "생산하다", "The factory produces cars."),
        ("recognize", "", "알아보다, 인정하다", "I didn't recognize him."),
        ("reduce", "", "줄이다", "We should reduce waste."),
        ("responsible", "", "책임이 있는", "He is responsible for the project."),
        ("suggest", "", "제안하다", "I suggest a short break."),
        ("support", "", "지지하다, 지원하다", "Friends support each other."),
        ("tradition", "", "전통", "This is an old tradition."),
        ("various", "", "다양한", "We sell various products."),
    ])

    static let japanese = StarterPack(id: "일본어 JLPT N5 기초", lang: .ja, detail: "기초 단어 32개 (읽기 포함)", entries: [
        ("私", "わたし", "나, 저", ""), ("あなた", "", "당신", ""), ("学生", "がくせい", "학생", ""),
        ("先生", "せんせい", "선생님", ""), ("友達", "ともだち", "친구", ""), ("家族", "かぞく", "가족", ""),
        ("水", "みず", "물", ""), ("食べる", "たべる", "먹다", ""), ("飲む", "のむ", "마시다", ""),
        ("行く", "いく", "가다", ""), ("来る", "くる", "오다", ""), ("見る", "みる", "보다", ""),
        ("聞く", "きく", "듣다, 묻다", ""), ("話す", "はなす", "이야기하다", ""), ("読む", "よむ", "읽다", ""),
        ("書く", "かく", "쓰다", ""), ("大きい", "おおきい", "크다", ""), ("小さい", "ちいさい", "작다", ""),
        ("新しい", "あたらしい", "새롭다", ""), ("古い", "ふるい", "오래되다, 낡다", ""),
        ("高い", "たかい", "높다, 비싸다", ""), ("安い", "やすい", "싸다", ""), ("今日", "きょう", "오늘", ""),
        ("明日", "あした", "내일", ""), ("昨日", "きのう", "어제", ""), ("毎日", "まいにち", "매일", ""),
        ("学校", "がっこう", "학교", ""), ("会社", "かいしゃ", "회사", ""), ("電車", "でんしゃ", "전철", ""),
        ("本", "ほん", "책", ""), ("天気", "てんき", "날씨", ""), ("好き", "すき", "좋아함", ""),
    ])

    static let chinese = StarterPack(id: "중국어 HSK 1 기초", lang: .zh, detail: "기초 단어 21개 (병음 포함)", entries: [
        ("你好", "nǐ hǎo", "안녕하세요", ""), ("谢谢", "xièxie", "고맙습니다", ""), ("再见", "zàijiàn", "안녕히 가세요", ""),
        ("我", "wǒ", "나", ""), ("你", "nǐ", "너", ""), ("他", "tā", "그", ""), ("她", "tā", "그녀", ""),
        ("爱", "ài", "사랑하다", ""), ("吃", "chī", "먹다", ""), ("喝", "hē", "마시다", ""), ("看", "kàn", "보다", ""),
        ("去", "qù", "가다", ""), ("来", "lái", "오다", ""), ("学习", "xuéxí", "공부하다", ""),
        ("老师", "lǎoshī", "선생님", ""), ("学生", "xuésheng", "학생", ""), ("朋友", "péngyou", "친구", ""),
        ("水", "shuǐ", "물", ""), ("大", "dà", "크다", ""), ("小", "xiǎo", "작다", ""), ("好", "hǎo", "좋다", ""),
    ])

    static let spanish = StarterPack(id: "스페인어 기초", lang: .es, detail: "기초 단어 20개", entries: [
        ("hola", "", "안녕", ""), ("gracias", "", "감사합니다", ""), ("por favor", "", "부탁합니다", ""),
        ("adiós", "", "안녕 (작별 인사)", ""), ("sí", "", "네", ""), ("no", "", "아니요", ""), ("agua", "", "물", ""),
        ("comer", "", "먹다", ""), ("beber", "", "마시다", ""), ("casa", "", "집", ""), ("amigo", "", "친구", ""),
        ("familia", "", "가족", ""), ("trabajo", "", "일, 직장", ""), ("escuela", "", "학교", ""), ("libro", "", "책", ""),
        ("hablar", "", "말하다", ""), ("querer", "", "원하다, 사랑하다", ""), ("ir", "", "가다", ""),
        ("grande", "", "큰", ""), ("pequeño", "", "작은", ""),
    ])
}
