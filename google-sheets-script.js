// ==========================================
// GOOGLE APPS SCRIPT WEB APP FOR TOCHE RENO
// ==========================================
// This script acts as your database backend for customer reviews & photo attachments.
// It reads approved reviews and routes new review submissions (with optional photos) into a pending queue.
// Runs inside Google's cloud for 100% free hosting.

function doGet(e) {
  try {
    var ss = SpreadsheetApp.getActiveSpreadsheet();
    // Read from "Reviews Approved" tab, fallback to active sheet
    var sheet = ss.getSheetByName("Reviews Approved") || ss.getActiveSheet();
    
    // Check if sheet is empty and initialize 5 columns
    if (sheet.getLastRow() === 0) {
      sheet.appendRow(["Name", "Rating", "Comment", "Timestamp", "Image"]);
    }
    
    var rows = sheet.getDataRange().getValues();
    var reviews = [];
    
    // Skip header row
    for (var i = 1; i < rows.length; i++) {
      reviews.push({
        name: rows[i][0] || "Anonymous",
        rating: parseInt(rows[i][1]) || 5,
        comment: rows[i][2] || "",
        timestamp: rows[i][3] || new Date().toISOString(),
        image: rows[i][4] || ""
      });
    }
    
    // Reverse to show newest reviews first
    reviews.reverse();
    
    return ContentService.createTextOutput(JSON.stringify({ status: "success", data: reviews }))
      .setMimeType(ContentService.MimeType.JSON);
  } catch (error) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: error.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}

function doPost(e) {
  try {
    var ss = SpreadsheetApp.getActiveSpreadsheet();
    // Post new submissions to "Reviews Pending" tab, fallback to active sheet
    var sheet = ss.getSheetByName("Reviews Pending") || ss.getActiveSheet();
    
    // Check if sheet is empty and initialize 5 columns
    if (sheet.getLastRow() === 0) {
      sheet.appendRow(["Name", "Rating", "Comment", "Timestamp", "Image"]);
    }
    
    // Parse JSON payload
    var rawContent = e.postData.contents;
    var data = JSON.parse(rawContent);
    
    var name = data.name || "Anonymous";
    var rating = parseInt(data.rating) || 5;
    var comment = data.comment || "";
    var timestamp = new Date().toISOString();
    var image = data.image || "";
    
    // Append row to pending queue
    sheet.appendRow([name, rating, comment, timestamp, image]);
    
    return ContentService.createTextOutput(JSON.stringify({ status: "success", message: "Review posted successfully to pending queue!" }))
      .setMimeType(ContentService.MimeType.JSON);
  } catch (error) {
    return ContentService.createTextOutput(JSON.stringify({ status: "error", message: error.toString() }))
      .setMimeType(ContentService.MimeType.JSON);
  }
}
