# 自動アップデートの設定手順（GitHub Releases）

GitHub を使ったことがない前提で、最初から順に書いています。
所要時間は初回で 20〜30 分程度です。

---

## 事前確認（これが通らないと以降は無意味）

**Windows PC のブラウザで https://github.com を開いてください。**

- 開ければ次へ進めます
- 「アクセスがブロックされました」等が出る場合、社内ネットワークが GitHub を遮断しています。この方式は使えないので、社内共有フォルダ方式（本書末尾）に切り替えてください

---

## 手順 1. GitHub アカウントを作る

すでに持っていれば飛ばしてください。

1. https://github.com/signup を開く
2. メールアドレス、パスワード、ユーザー名を入力
   - **ユーザー名は後で URL に入ります**（例: `taro-yamada`）。あとから変更もできますが、変えると更新URLが壊れるので慎重に決めてください
3. メールに届く確認コードを入力
4. プラン選択が出たら **Free** を選ぶ

---

## 手順 2. リポジトリを作る

「リポジトリ」はファイル置き場のことです。

1. 右上の **＋** → **New repository**
2. 次のように設定します

   | 項目 | 設定 |
   |---|---|
   | Repository name | `fastshot`（好きな名前で可。英数字とハイフン） |
   | Description | 空でOK |
   | 公開設定 | **Public を選ぶ** |
   | Add a README file | **チェックを入れる** |
   | その他 | 触らない |

3. **Create repository** を押す

> **Public にする理由** — Private だと更新ファイルの取得に認証が必要になり、自動アップデートが動きません。
>
> **README にチェックを入れる理由** — 中身が空のリポジトリには Releases 機能が出てきません。1ファイルでも入っている必要があります。

これで `https://github.com/<ユーザー名>/fastshot` ができます。この `<ユーザー名>/fastshot` の部分を以降使うので控えておいてください。

---

## 手順 3. Mac 側でマニフェストを作る

Mac のターミナルで作業します。3-1 から順にやってください。

### 3-1. ターミナルを開く

**Command + Space** を押して Spotlight を出し、`ターミナル` と入力して Enter。
黒い（または白い）文字だけの window が開きます。

### 3-2. プロジェクトフォルダに移動する

`cd` は「フォルダを移動する」命令です。次の行を**まるごとコピーして貼り付け**、Enter を押してください。

```bash
cd "/Volumes/WD-SSD-1T 1/Claude-SSD/Project/Screenshot for win"
```

> **引用符（"）を消さないでください。** このパスには空白が含まれているため、引用符が無いと別のフォルダとして解釈されて失敗します。

**うまく移動できたか確認する方法** — 次を実行するとフォルダの中身が出ます。

```bash
ls
```

`README.md  build-mac.sh  dist  src  tools` のような一覧が出れば正しい場所にいます。

<details>
<summary>パスを手で打ちたくない場合（ドラッグで入力する方法）</summary>

1. ターミナルに `cd ` と入力する（**cd のあとに半角スペース**）
2. Finder でプロジェクトフォルダを開き、そのフォルダ自体をターミナルの window にドラッグ＆ドロップ
3. パスが自動で入力されるので Enter

</details>

### 3-3. 最新版をビルドする

exe を作り直しておきます。すでにビルド済みなら数秒で終わります。

```bash
./build-mac.sh
```

最後に `出力: .../dist/FastShot.exe` と出れば成功です。

### 3-4. マニフェストを生成する

**`<ユーザー名>` を手順 2 で決めた自分の GitHub ユーザー名に置き換えて**実行します。

```bash
./tools/make-release.sh <ユーザー名>/fastshot "First release"
```

たとえばユーザー名が `taro-yamada` なら次のようになります。

```bash
./tools/make-release.sh taro-yamada/fastshot "First release"
```

- 第 1 引数（`taro-yamada/fastshot`）は **ユーザー名／リポジトリ名**。手順 2 で作ったものと完全に一致させてください
- 第 2 引数（`"First release"`）は更新内容の説明です。更新ダイアログに表示されます。**引用符で囲んでください**。省略も可能です
- 説明は**英数字で書いてください**。日本語だと更新ダイアログで文字化けします

### 3-5. 結果を確認する

成功すると次のように表示され、`dist` フォルダが Finder で開きます。

```
============================================================
 生成: dist/latest.ini
------------------------------------------------------------
[fastshot]
version=1.1.0
url=https://github.com/taro-yamada/fastshot/releases/latest/download/FastShot.exe
notes=First release
------------------------------------------------------------
```

**`url` の行に自分のユーザー名が正しく入っているか確認してください。** ここが間違っていると更新が動きません。

開いた Finder の window に、アップロードする 2 つのファイルが入っています。

- **FastShot.exe**（約 1.4MB）
- **latest.ini**（数百バイト）

この window はそのまま開いておいてください。手順 4 でここからブラウザにドラッグします。

### 3-6. エラーが出たとき

| 表示 | 意味と対処 |
|---|---|
| `no such file or directory` | フォルダ移動ができていません。3-2 をやり直してください |
| `permission denied` | 実行権限がありません。`chmod +x tools/make-release.sh` を実行してから再試行 |
| `[エラー] リポジトリは <owner>/<repo> の形式で...` | `/` を忘れています。`fastshot` ではなく `ユーザー名/fastshot` と書いてください |
| `[注意] dist/FastShot.exe がありません` | 3-3 のビルドを飛ばしています。`./build-mac.sh` を実行してください |

### このスクリプトが何をしているか

やっていることは単純で、**テキストファイルを 1 つ作っているだけ**です。

1. `src/update.h` に書かれているバージョン番号（現在 `1.1.0`）を読み取る
2. 指定されたユーザー名から、更新ファイルのダウンロード URL を組み立てる
3. その 2 つを `dist/latest.ini` に書き出す

FastShot はこのファイルを見て「配布されている版は 1.1.0 で、自分は 1.1.0 だから更新なし」と判断します。手で書いても構いませんが、バージョンの書き間違いを防ぐためにスクリプトにしてあります。

---

## 手順 4. リリースを作ってファイルを上げる

1. リポジトリのページを開く
2. 右側のサイドバーに **Releases** という欄があります。その中の **Create a new release** を押す
   - 見当たらない場合は URL に直接 `/releases/new` を足してください
     （例: `https://github.com/taro-yamada/fastshot/releases/new`）

3. **Choose a tag** をクリックし、入力欄に `v1.1.0` と打つ
   - 下に **「+ Create new tag: v1.1.0 on publish」** と出るので、それをクリック
   - 「タグ」はバージョンの目印です。既存のものを選ぶのではなく、毎回新しく作ります

4. **Release title** に `v1.1.0` と入力

5. **Attach binaries by dropping them here or selecting them** と書かれた枠に、
   Finder から次の 2 ファイルをドラッグ＆ドロップ

   - `dist/FastShot.exe`
   - `dist/latest.ini`

   アップロードのバーが 100% になるまで待ちます（exe は 1.4MB なのですぐ終わります）

6. **「This is a pre-release」にチェックを入れない**

   これが唯一の必須確認事項です。チェックすると「最新」から除外され、更新チェックが見つけられなくなります。

   > **「Set as latest release」が見当たらなくても問題ありません。**
   > このチェックボックスを使わなかった場合、GitHub はバージョン番号（セマンティックバージョニング）を見て
   > 自動的に「最新」を判定します。リリースが 1 つしかない初回は、当然それが最新になります。
   > 表示される場合はチェックを入れておいても構いません。

7. **Publish release** を押す

8. 公開後、リリース一覧で**緑色の `Latest` バッジ**が付いていることを確認してください。
   付いていれば正しく最新として認識されています。

---

## 手順 5. URL が正しく動くか確認する

ブラウザのアドレス欄に次を貼って開いてください（`<ユーザー名>` は置き換え）。

```
https://github.com/<ユーザー名>/fastshot/releases/latest/download/latest.ini
```

**`latest.ini` の中身が表示されるか、ファイルとしてダウンロードされれば成功です。**

404 が出る場合、次のどれかです。

| 症状 | 原因 |
|---|---|
| 404 Not Found | 添付ファイル名が `latest.ini` になっていない |
| リポジトリごと 404 | Private のままになっている |
| Releases が空 | Publish release を押していない、または pre-release にしてしまった |

同様に `.../download/FastShot.exe` も開けるか確認しておくと確実です。

---

## 手順 6. Windows 側の設定

1. FastShot を起動する（すでに常駐していればそのまま）
2. タスクトレイのアイコンを**右クリック** → **Open config file**
   - メモ帳で `config.ini` が開きます
3. `[update]` という行を探し、`url=` の右側に手順 5 の URL を貼り付ける

   ```ini
   [update]
   url=https://github.com/<ユーザー名>/fastshot/releases/latest/download/latest.ini
   checkOnStartup=1
   ```

   > `[update]` セクションが見当たらない場合は、一度 FastShot を再起動してから開き直してください。起動時に不足項目が補われます。

4. メモ帳で**上書き保存**（Ctrl+S）して閉じる
5. トレイアイコン右クリック → **Exit** で終了し、`FastShot.exe` をもう一度起動

これで設定完了です。

---

## 手順 7. 動作テスト

今の版と同じ 1.1.0 のままだと「更新なし」と判定されるので、わざと新しい版があることにして試します。

1. GitHub のリリースページを開く
2. `latest.ini` の右にある編集（リリースの **Edit** ボタン）から、いったん `latest.ini` を削除して差し替えるか、
   Mac で `dist/latest.ini` の `version=1.1.0` を **`version=1.1.1`** に書き換えて上げ直す
3. Windows で FastShot を再起動

**「FastShot 1.1.1 is available.」というダイアログが出れば成功です。**

- 「はい」を押すと exe をダウンロードして再起動しますが、中身は 1.1.0 のままなので、また同じダイアログが出ます。テストが済んだら `version` を `1.1.0` に戻してください
- ダイアログが出ない場合は、トレイメニューの **Check for updates...** を押すとエラー内容が表示されます

---

## 次回以降の更新手順（ここだけ覚えれば運用できます）

新しい版を配る手順は 4 ステップです。

1. **バージョンを上げる** — `src/update.h` の
   ```cpp
   #define FASTSHOT_VERSION L"1.1.0"
   ```
   を `L"1.2.0"` などに書き換える

2. **ビルドする**
   ```bash
   ./build-mac.sh
   ```

3. **マニフェストを作る**
   ```bash
   ./tools/make-release.sh <ユーザー名>/fastshot "変更点をここに"
   ```

4. **GitHub で新しいリリースを作る** — 手順 4 と同じ。タグは `v1.2.0`、
   添付は `dist/FastShot.exe` と `dist/latest.ini` の 2 つ

各PCは次回起動時に更新に気づき、確認ダイアログを出します。`config.ini` は一度設定すれば変更不要です。

---

## よくある詰まりどころ

| 症状 | 対処 |
|---|---|
| ファイル名にバージョンを付けてしまった | 添付は必ず `FastShot.exe` / `latest.ini` のまま。`FastShot-1.2.0.exe` だと URL が解決できません |
| 更新に気づかない | `version` が現在の版より**大きい**か確認（1.1.0 → 1.1.1 は OK、1.1.0 → 1.1.0 は変化なし） |
| Check for updates でエラー | URL をブラウザで開けるか確認。開けないなら GitHub 側、開けるなら社内プロキシの可能性 |
| 更新後に「すでに起動しています」 | 旧プロセスの終了待ちは最大12秒です。それ以上かかる環境では手動で起動し直してください |
| ウイルス対策に止められた | 未署名 exe の自己置換はマルウェアと似た挙動です。IT 部門への確認が必要かもしれません |

---

## 社内共有フォルダを使う場合

GitHub が使えない環境向けの代替です。コードの変更は不要で、置き場所が変わるだけです。

1. 共有フォルダに `FastShot.exe` と `latest.ini` を置く
2. `latest.ini` の `url` を UNC パスにする

   ```ini
   [fastshot]
   version=1.2.0
   url=\\server\share\FastShot\FastShot.exe
   notes=What changed
   ```

3. 各PCの `config.ini` を次のようにする

   ```ini
   [update]
   url=\\server\share\FastShot\latest.ini
   checkOnStartup=1
   ```

インターネット通信が発生せず、単なるファイルコピーになるため、管理された環境でもブロックされにくい方式です。
